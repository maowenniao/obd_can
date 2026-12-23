#include "koleos_board.h"
#include "koleos_can.h"
#include "koleos_fsm.h"
#include "koleos_imu.h"
#include "koleos_ota.h"
#include "koleos_ui.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "koleos";

static koleos_fsm_t s_fsm;
static bool s_input_busy;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void enter_deep_sleep(void)
{
    ESP_LOGI(TAG, "Preparing deep sleep, wake on GPIO %d CAN RX", KOLEOS_PIN_TWAI_RX);
    koleos_can_stop();
    koleos_board_pmu_prepare_sleep();
    gpio_reset_pin((gpio_num_t)KOLEOS_PIN_TWAI_RX);
    gpio_set_direction((gpio_num_t)KOLEOS_PIN_TWAI_RX, GPIO_MODE_INPUT);
    gpio_pullup_en((gpio_num_t)KOLEOS_PIN_TWAI_RX);
    ESP_ERROR_CHECK(esp_sleep_enable_ext0_wakeup((gpio_num_t)KOLEOS_PIN_TWAI_RX, 0));
    esp_deep_sleep_start();
}

static void ui_task(void *arg)
{
    (void)arg;
    if (!koleos_board_lock()) {
        ESP_LOGE(TAG, "LVGL lock failed during UI init");
        vTaskDelete(NULL);
        return;
    }
    koleos_ui_init();
    koleos_board_unlock();

    uint32_t last_can_seen_ms = 0;
    uint64_t last_rx = 0;
    int hour = -1;
    uint32_t last_hour_ms = 0;
    bool hour_valid = false;
    uint32_t last_batt_ms = 0;
    bool batt_sampled = false;

    while (1) {
        uint32_t t = now_ms();
#if CONFIG_KOLEOS_DEMO_MODE
        koleos_can_inject_demo(t);
#endif
        /* Sample swipe state first so IMU/UI work stays off Core 1 for the
         * whole drag and snap animation. */
        if (koleos_board_lock()) {
            s_input_busy = koleos_ui_input_busy();
            koleos_board_unlock();
        }
        /* Touch CST9217, QMI8658, and AXP2101 share I2C GPIO 14/15. Leave the
         * bus free while a swipe is active so touch reads have no contention. */
        if (!s_input_busy) {
            (void)koleos_imu_sample();
        }
        /* Always sample the real onboard Li-Po, including in demo mode. */
        if (!s_input_busy && (!batt_sampled || (t - last_batt_ms) >= 1500u)) {
            (void)koleos_board_sample_battery();
            last_batt_ms = t;
            batt_sampled = true;
        }

        koleos_snapshot_t snap;
        koleos_can_snapshot(&snap);

        if (snap.last_rx_us != 0 && snap.last_rx_us != last_rx) {
            last_rx = snap.last_rx_us;
            last_can_seen_ms = t;
            koleos_fsm_on_can(&s_fsm, t);
        }
        (void)last_can_seen_ms;
        koleos_fsm_set_sleep_hold(&s_fsm, koleos_ota_is_active());
        koleos_fsm_tick(&s_fsm, t);

        /* Double safeguard: pause OBD battery charging as soon as the vehicle
         * shuts off (SUMMARY/FADE/SLEEP) if a healthy onboard Li-Po (>=20%) is
         * detected; deep sleep still triggers after the fade finishes. */
        if (!s_input_busy) {
            bool engine_off = (s_fsm.state == KOLEOS_FSM_SUMMARY ||
                               s_fsm.state == KOLEOS_FSM_FADE ||
                               s_fsm.state == KOLEOS_FSM_SLEEP);
            (void)koleos_board_apply_power_policy(engine_off);
        }

#if !CONFIG_KOLEOS_DEMO_MODE
        {
            vehicle_telemetry_t imu_telem = {0};
            koleos_imu_apply_to_telemetry(&imu_telem);
            koleos_can_apply_imu(&imu_telem);
            koleos_can_snapshot(&snap);
        }
#endif

        koleos_attitude_t att = {0};
        bool imu_ok = false;
        if (!s_input_busy) {
            imu_ok = koleos_board_read_attitude(&att);
        }

        if (!s_input_busy && (!hour_valid || (t - last_hour_ms) >= 45000u)) {
            hour = koleos_board_hour_local();
            last_hour_ms = t;
            hour_valid = true;
        }

        koleos_ota_snapshot_t ota;
        koleos_ota_snapshot(&ota);

        if (!s_input_busy && koleos_board_lock()) {
            s_input_busy = koleos_ui_input_busy();
            if (!s_input_busy) {
                koleos_ui_tick(&snap, &s_fsm, &ota, att.roll_deg, att.pitch_deg, imu_ok && att.valid, hour);
            }
            koleos_board_unlock();
        }

        if (s_fsm.request_deep_sleep && !koleos_ota_is_active()) {
            vTaskDelay(pdMS_TO_TICKS(50));
            enter_deep_sleep();
        }

        /* Yield so the Core 1 LVGL task can finish the swipe without waiting
         * on koleos_board_lock() for a telemetry redraw. */
        vTaskDelay(pdMS_TO_TICKS(s_input_busy ? 10 : 30));
    }
}

void app_main(void)
{
    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs);

    ESP_LOGI(TAG, "Koleos II OBD gauge starting");
    koleos_fsm_init(&s_fsm);
#if CONFIG_KOLEOS_DEMO_MODE
    koleos_fsm_set_demo_hold(&s_fsm, true);
    ESP_LOGW(TAG, "Demo/simulation mode is enabled");
#endif

    if (!koleos_board_init()) {
        ESP_LOGE(TAG, "Board init failed");
        return;
    }
    (void)esp_ota_mark_app_valid_cancel_rollback();
    if (!koleos_ota_init()) {
        ESP_LOGW(TAG, "OTA init failed; Wi-Fi remains off");
    }
    if (!koleos_imu_init()) {
        ESP_LOGW(TAG, "QMI8658 init failed");
    }

#if !CONFIG_KOLEOS_DEMO_MODE
    if (!koleos_can_start()) {
        ESP_LOGE(TAG, "TWAI start failed");
    }
#else
    /* Demo still brings TWAI up so a live bus can be logged if present. */
    (void)koleos_can_start();
#endif

    xTaskCreatePinnedToCore(ui_task, "ui", 12288, NULL, 5, NULL, 1);
}
