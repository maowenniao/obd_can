#include "koleos_ble.h"
#include "koleos_board.h"
#include "koleos_can.h"
#include "koleos_fsm.h"
#include "koleos_imu.h"
#include "koleos_lte.h"
#include "koleos_ota.h"
#include "koleos_stats.h"
#include "koleos_ui.h"

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "koleos";

static koleos_fsm_t s_fsm;
static koleos_stats_t s_stats;
static bool s_sd_reset_pending;
static uint32_t s_sd_reset_ymd;
static bool s_input_busy;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void load_stats_nvs(void)
{
    koleos_stats_init(&s_stats);
    nvs_handle_t h = 0;
    if (nvs_open("koleos", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    koleos_stats_blob_t blob;
    size_t len = sizeof(blob);
    if (nvs_get_blob(h, "stats", &blob, &len) == ESP_OK && len == sizeof(blob)) {
        if (!koleos_stats_import_blob(&s_stats, &blob)) {
            koleos_stats_init(&s_stats);
        }
    }
    nvs_close(h);
}

static void save_stats_nvs(bool force)
{
    if (!force && !s_stats.dirty) {
        return;
    }
    nvs_handle_t h = 0;
    if (nvs_open("koleos", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    koleos_stats_blob_t blob;
    koleos_stats_export_blob(&s_stats, &blob);
    if (nvs_set_blob(h, "stats", &blob, sizeof(blob)) == ESP_OK &&
        nvs_commit(h) == ESP_OK) {
        s_stats.dirty = false;
    }
    nvs_close(h);
}

static void save_stats_sd(bool force)
{
    if ((!force && !s_stats.sd_dirty) || !koleos_board_sd_detected()) {
        return;
    }
    if (koleos_board_save_sd_stats(&s_stats, s_sd_reset_ymd, s_sd_reset_pending)) {
        s_stats.sd_dirty = false;
        s_sd_reset_pending = false;
    }
}

static void configure_rtc_wake_input(gpio_num_t pin)
{
    rtc_gpio_init(pin);
    rtc_gpio_set_direction(pin, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(pin);
    rtc_gpio_pulldown_dis(pin);
}

static uint64_t arm_wake_pin_if_high(gpio_num_t pin, const char *name)
{
    if (rtc_gpio_get_level(pin) == 1) {
        ESP_LOGI(TAG, "Deep sleep wake armed on GPIO %d (%s)", (int)pin, name);
        return 1ULL << (uint32_t)pin;
    }
    ESP_LOGW(TAG, "Skipping GPIO %d (%s) wake: pin reads LOW before sleep", (int)pin, name);
    return 0;
}

static void enter_deep_sleep(void)
{
    const gpio_num_t can_rx = (gpio_num_t)KOLEOS_PIN_TWAI_RX;
    const gpio_num_t tp_int = (gpio_num_t)KOLEOS_PIN_TP_INT;

    ESP_LOGI(TAG, "Preparing deep sleep, EXT1 dual wake: GPIO %d (CAN RX) + GPIO %d (Touch INT)",
             (int)can_rx, (int)tp_int);
    koleos_board_play_shutdown_chime();
    vTaskDelay(pdMS_TO_TICKS(350));
    save_stats_nvs(false);
    koleos_snapshot_t sleep_snap;
    koleos_can_snapshot(&sleep_snap);
    koleos_lte_send_trip_end_and_park(&sleep_snap.telem);
    koleos_can_stop();
    save_stats_sd(s_sd_reset_pending);
    koleos_ble_stop();
    koleos_lte_stop();
    koleos_board_pmu_prepare_sleep();

    configure_rtc_wake_input(can_rx);
    configure_rtc_wake_input(tp_int);
    vTaskDelay(pdMS_TO_TICKS(5));

    uint64_t pin_mask = 0;
    pin_mask |= arm_wake_pin_if_high(can_rx, "CAN RX");
    pin_mask |= arm_wake_pin_if_high(tp_int, "Touch INT");

    if (pin_mask != 0) {
        ESP_ERROR_CHECK(esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON));
        ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup_io(pin_mask, ESP_EXT1_WAKEUP_ANY_LOW));
    } else {
        ESP_LOGW(TAG, "No EXT1 wake pins idle HIGH; sleeping without EXT1 wake");
    }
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
    ESP_LOGI(TAG, "UI ready; internal DMA free=%u largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));

    uint32_t last_can_seen_ms = 0;
    uint64_t last_rx = 0;
    int hour = -1;
    uint32_t date_ymd = 0;
    uint32_t last_hour_ms = 0;
    uint32_t last_rtc_seq = 0;
    uint32_t last_rtc_str_ms = 0;
    bool rtc_str_init = false;
    char rtc_str[32] = {0};
    bool hour_valid = false;
    uint32_t last_batt_ms = 0;
    bool batt_sampled = false;
    uint32_t last_stats_save_ms = 0;
    bool was_engine_off = false;
    bool sd_flush_engine_off = false;
    koleos_tl_phase_t prev_tl_phase = KOLEOS_TL_PHASE_NONE;
    uint16_t prev_tl_sec = 0u;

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
        koleos_ota_snapshot_t ota;
        koleos_ota_snapshot(&ota);
        bool ota_suppress_tl = (ota.state == KOLEOS_OTA_FLASHING ||
                                ota.state == KOLEOS_OTA_REBOOTING);
        koleos_tl_view_t tl;
        koleos_ble_tick(t, ota_suppress_tl, &tl);

        if (!tl.preempt) {
            prev_tl_phase = tl.phase;
            prev_tl_sec = 0u;
        } else if (tl.phase == KOLEOS_TL_PHASE_PREEMPT_RED) {
            if (tl.remaining_sec >= 1u && tl.remaining_sec <= 5u &&
                (prev_tl_phase != KOLEOS_TL_PHASE_PREEMPT_RED ||
                 tl.remaining_sec != prev_tl_sec)) {
                koleos_board_play_tl_tick(tl.remaining_sec == 1u);
                prev_tl_sec = tl.remaining_sec;
            }
            prev_tl_phase = tl.phase;
        } else if (tl.phase == KOLEOS_TL_PHASE_PREEMPT_GREEN) {
            if (prev_tl_phase != KOLEOS_TL_PHASE_PREEMPT_GREEN) {
                koleos_board_play_tl_go();
            }
            prev_tl_phase = tl.phase;
            prev_tl_sec = 0u;
        }

        koleos_fsm_set_sleep_hold(&s_fsm, ota.active || ota.wifi_on || tl.preempt);
        koleos_fsm_tick(&s_fsm, t);

        /* Double safeguard: when the vehicle shuts off (SUMMARY/FADE/SLEEP),
         * charge only if the onboard Li-Po drops below 20% and keep charging
         * until >50%; otherwise pause charging. Deep sleep still triggers
         * after the fade finishes. */
        bool engine_off = (s_fsm.state == KOLEOS_FSM_SUMMARY ||
                           s_fsm.state == KOLEOS_FSM_FADE ||
                           s_fsm.state == KOLEOS_FSM_SLEEP);
        if (!s_input_busy) {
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

        uint32_t rtc_seq = koleos_board_rtc_sync_seq();
        if (!s_input_busy &&
            (!hour_valid || rtc_seq != last_rtc_seq || (t - last_hour_ms) >= 45000u)) {
            hour = koleos_board_hour_local();
            date_ymd = koleos_board_date_ymd();
            last_hour_ms = t;
            hour_valid = true;
        }
        if (!s_input_busy &&
            (!rtc_str_init || rtc_seq != last_rtc_seq || (t - last_rtc_str_ms) >= 500u)) {
            if (!koleos_board_get_time_str(rtc_str, sizeof(rtc_str))) {
                rtc_str[0] = '\0';
            }
            last_rtc_str_ms = t;
            rtc_str_init = true;
        }
        if (!s_input_busy) {
            last_rtc_seq = rtc_seq;
        }

        koleos_stats_tick(&s_stats, t, date_ymd,
                          snap.telem.speed_kmh.valid, snap.telem.speed_kmh.value,
                          snap.telem.rpm.valid, snap.telem.rpm.value);

        if (koleos_ui_take_stats_reset()) {
            koleos_stats_reset_today(&s_stats, date_ymd);
            save_stats_nvs(true);
            last_stats_save_ms = t;
            s_sd_reset_pending = true;
            s_sd_reset_ymd = date_ymd;
            s_stats.sd_dirty = true;
        } else if ((engine_off && !was_engine_off) ||
                   (s_stats.dirty && (t - last_stats_save_ms) >= 30000u)) {
            save_stats_nvs(false);
            last_stats_save_ms = t;
        }

        koleos_ota_snapshot(&ota);

        if (engine_off && !was_engine_off) {
            sd_flush_engine_off = true;
            koleos_lte_send_trip_end_and_park(&snap.telem);
        } else if (!engine_off) {
            sd_flush_engine_off = false;
        }

        {
            axp2101_battery_t dev_bat;
            koleos_board_copy_battery(&dev_bat);
            int dev_bat_pct = (dev_bat.valid && dev_bat.bat_present) ? (int)dev_bat.percent : -1;
            bool lte_driving = (!engine_off && s_fsm.state == KOLEOS_FSM_RUNNING);
            koleos_lte_tick(t, &snap, lte_driving, dev_bat_pct, date_ymd, s_input_busy);
        }

        /* Sync daily driving records from NVS to SD card only after engine off
         * (or on explicit manual reset), avoiding SD mount/I/O contention while driving. */
        if (!s_input_busy && !ota.active && !ota.wifi_on &&
            !koleos_can_log_is_active() &&
            koleos_ui_boot_done() && s_stats.sd_dirty &&
            koleos_board_sd_detected() &&
            (s_sd_reset_pending || sd_flush_engine_off)) {
            if (s_stats.dirty) {
                save_stats_nvs(false);
            }
            save_stats_sd(s_sd_reset_pending);
            if (!s_stats.sd_dirty) {
                sd_flush_engine_off = false;
            }
        }
        was_engine_off = engine_off;

        bool tl_urgent = tl.preempt || tl.phase != KOLEOS_TL_PHASE_NONE;
        if ((!s_input_busy || tl_urgent) && koleos_board_lock()) {
            s_input_busy = koleos_ui_input_busy();
            if (!s_input_busy || tl_urgent) {
                koleos_ui_tick(&snap, &s_fsm, &ota, &s_stats, &tl,
                               att.roll_deg, att.pitch_deg, imu_ok && att.valid, hour, rtc_str);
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
    load_stats_nvs();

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
    {
        bool need_sd_sync = false;
        if (koleos_board_load_sd_stats(&s_stats, &need_sd_sync) && s_stats.dirty) {
            save_stats_nvs(false);
        }
        if (need_sd_sync) {
            s_stats.sd_dirty = true;
        }
        /* Flush any pre-existing NVS records missing from SD at boot before
         * starting CAN/UI/BLE tasks so driving incurs zero SD I/O overhead. */
        if (s_stats.sd_dirty) {
            save_stats_sd(false);
        }
    }
    (void)esp_ota_mark_app_valid_cancel_rollback();
    if (!koleos_ota_init()) {
        ESP_LOGW(TAG, "OTA init failed; Wi-Fi remains off");
    } else if (koleos_board_date_ymd() == 0u) {
        koleos_ota_request_time_sync();
    }
    if (!koleos_imu_init()) {
        ESP_LOGW(TAG, "QMI8658 init failed");
    }
    if (!koleos_ble_init()) {
        ESP_LOGW(TAG, "BLE traffic-light peripheral unavailable");
    }
    if (!koleos_lte_init()) {
        ESP_LOGW(TAG, "ML307C LTE UART link unavailable");
    }

#if !CONFIG_KOLEOS_DEMO_MODE
    if (!koleos_can_start()) {
        ESP_LOGE(TAG, "TWAI start failed");
    }
#else
    /* Demo still brings TWAI up so live bus diagnostics remain available if present. */
    (void)koleos_can_start();
#endif

    xTaskCreatePinnedToCore(ui_task, "ui", 12288, NULL, 5, NULL, 1);
}
