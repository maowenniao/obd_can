#include "koleos_can.h"

#include "koleos_board.h"
#include "koleos_demo.h"

#include "driver/twai.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "koleos_can";

#define KOLEOS_CAN_RX_EXIT_BIT   BIT0
#define KOLEOS_CAN_UDS_EXIT_BIT  BIT1
#define KOLEOS_CAN_STOP_WAIT_MS  500

static SemaphoreHandle_t s_mux;
static EventGroupHandle_t s_exit_evt;
static vehicle_telemetry_t s_telem;
static koleos_fuel_filter_t s_fuel;
static _Atomic bool s_running;
static _Atomic bool s_diag;
static TaskHandle_t s_rx_task;
static TaskHandle_t s_uds_task;

static bool diag_id(uint32_t id)
{
    switch (id) {
    case KOLEOS_ID_ENGINE:
    case KOLEOS_ID_WHEEL_FRONT:
    case KOLEOS_ID_COOLANT:
    case KOLEOS_ID_FUEL:
    case KOLEOS_ID_TPMS:
    case KOLEOS_UDS_BCM_REQ:
    case KOLEOS_UDS_BCM_RSP:
    case KOLEOS_UDS_TCM_REQ:
    case KOLEOS_UDS_TCM_RSP:
    case KOLEOS_UDS_ECM_REQ:
    case KOLEOS_UDS_ECM_RSP:
    case KOLEOS_UDS_USM_REQ:
    case KOLEOS_UDS_USM_RSP:
        return true;
    default:
        return false;
    }
}

static uint8_t clamp_dlc(uint8_t dlc)
{
    return koleos_clamp_can_dlc(dlc);
}

static void log_hex(const char *dir, uint32_t id, const uint8_t *data, uint8_t dlc)
{
    if (!atomic_load(&s_diag) || !diag_id(id) || data == NULL) {
        return;
    }
    dlc = clamp_dlc(dlc);
    char line[80];
    int n = snprintf(line, sizeof(line), "%s %03lX [%u]", dir, (unsigned long)id, dlc);
    for (uint8_t i = 0; i < dlc && n < (int)sizeof(line) - 4; ++i) {
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %02X", data[i]);
    }
    ESP_LOGI(TAG, "%s", line);
}

static void apply_fuel_locked(uint32_t now_ms)
{
    koleos_fuel_push(&s_fuel, now_ms, s_telem.fuel_raw_l.valid, s_telem.fuel_raw_l.value);
    koleos_fuel_tick(&s_fuel, now_ms);
}

static bool handle_uds_response_locked(uint32_t id, const uint8_t *data, uint8_t dlc,
                                       uint8_t tpms_pos[4])
{
    uint16_t did = 0;
    bool logged_tpms = false;
    if (!koleos_uds_did_from_frame(data, dlc, &did)) {
        uint8_t payload[8];
        uint8_t plen = 0;
        if (koleos_uds_parse_read_response(data, dlc, 0, payload, sizeof(payload), &plen) ==
            KOLEOS_UDS_NEGATIVE) {
            ESP_LOGD(TAG, "UDS negative from %03lX", (unsigned long)id);
        }
        return false;
    }

    size_t n = 0;
    const koleos_uds_job_t *jobs = koleos_uds_jobs(&n);
    for (size_t i = 0; i < n; ++i) {
        if (jobs[i].rsp_id != id || jobs[i].did != did) {
            continue;
        }
        uint8_t payload[8];
        uint8_t plen = 0;
        koleos_uds_status_t st = koleos_uds_parse_read_response(data, dlc, did,
                                                                payload, sizeof(payload), &plen);
        if (st == KOLEOS_UDS_OK && plen >= jobs[i].min_payload) {
            koleos_uds_apply_payload(&s_telem, (uint16_t)id, did, payload, plen);
            if (atomic_load(&s_diag) && did == KOLEOS_DID_BCM_TPMS_POS && plen >= 4 &&
                tpms_pos != NULL) {
                memcpy(tpms_pos, payload, 4);
                logged_tpms = true;
            }
        }
        return logged_tpms;
    }
    return false;
}

static void signal_exit(EventBits_t bit)
{
    if (s_exit_evt) {
        xEventGroupSetBits(s_exit_evt, bit);
    }
}

static void rx_task(void *arg)
{
    (void)arg;
    twai_message_t msg;
    while (atomic_load(&s_running)) {
        esp_err_t err = twai_receive(&msg, pdMS_TO_TICKS(50));
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
        if (!s_mux) {
            continue;
        }
        if (err != ESP_OK) {
            xSemaphoreTake(s_mux, portMAX_DELAY);
            koleos_fuel_tick(&s_fuel, now_ms);
            xSemaphoreGive(s_mux);
            continue;
        }
        if (msg.extd || msg.rtr) {
            continue;
        }

        uint8_t dlc = clamp_dlc(msg.data_length_code);
        log_hex("RX", msg.identifier, msg.data, dlc);

        uint8_t tpms_pos[4] = {0};
        bool have_tpms = false;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        vehicle_telemetry_note_rx(&s_telem, (uint64_t)esp_timer_get_time());
        if (!koleos_decode_passive(&s_telem, msg.identifier, msg.data, dlc)) {
            have_tpms = handle_uds_response_locked(msg.identifier, msg.data, dlc, tpms_pos);
        }
        if (msg.identifier == KOLEOS_ID_FUEL) {
            apply_fuel_locked(now_ms);
        } else {
            koleos_fuel_tick(&s_fuel, now_ms);
        }
        vehicle_telemetry_update_trip_max(&s_telem);
        xSemaphoreGive(s_mux);

        if (have_tpms) {
            ESP_LOGI(TAG, "TPMS 22 41 02 slot positions %02X %02X %02X %02X",
                     tpms_pos[0], tpms_pos[1], tpms_pos[2], tpms_pos[3]);
        }
    }
    signal_exit(KOLEOS_CAN_RX_EXIT_BIT);
    vTaskDelete(NULL);
}

static void uds_task(void *arg)
{
    (void)arg;
    size_t n = 0;
    const koleos_uds_job_t *jobs = koleos_uds_jobs(&n);
    size_t idx = 0;
    while (atomic_load(&s_running)) {
        const koleos_uds_job_t *job = &jobs[idx];
        twai_message_t tx = {0};
        tx.identifier = job->req_id;
        tx.data_length_code = 8;
        koleos_uds_build_request(job->did, tx.data);
        log_hex("TX", tx.identifier, tx.data, tx.data_length_code);
        (void)twai_transmit(&tx, pdMS_TO_TICKS(20));
        idx = (idx + 1u) % n;
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
    }
    signal_exit(KOLEOS_CAN_UDS_EXIT_BIT);
    vTaskDelete(NULL);
}

static bool ensure_state(void)
{
    if (!s_mux) {
        s_mux = xSemaphoreCreateMutex();
        if (!s_mux) {
            ESP_LOGE(TAG, "CAN mutex create failed");
            return false;
        }
        vehicle_telemetry_init(&s_telem);
        koleos_fuel_init(&s_fuel);
    }
    if (!s_exit_evt) {
        s_exit_evt = xEventGroupCreate();
        if (!s_exit_evt) {
            ESP_LOGE(TAG, "CAN exit event group create failed");
            return false;
        }
    }
    return true;
}

bool koleos_can_start(void)
{
    if (atomic_load(&s_running)) {
        return true;
    }
    if (!ensure_state()) {
        return false;
    }
#if CONFIG_KOLEOS_DIAG_HEX_LOG
    atomic_store(&s_diag, true);
#else
    atomic_store(&s_diag, false);
#endif

    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(
        (gpio_num_t)KOLEOS_PIN_TWAI_TX, (gpio_num_t)KOLEOS_PIN_TWAI_RX, TWAI_MODE_NORMAL);
    g.intr_flags = ESP_INTR_FLAG_LEVEL1 | ESP_INTR_FLAG_SHARED;
    twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&g, &t, &f) != ESP_OK) {
        ESP_LOGE(TAG, "TWAI install failed");
        return false;
    }
    if (twai_start() != ESP_OK) {
        ESP_LOGE(TAG, "TWAI start failed");
        twai_driver_uninstall();
        return false;
    }

    xEventGroupClearBits(s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT);
    atomic_store(&s_running, true);
    if (xTaskCreatePinnedToCore(rx_task, "twai_rx", 4096, NULL, 10, &s_rx_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "TWAI RX task create failed");
        atomic_store(&s_running, false);
        twai_stop();
        twai_driver_uninstall();
        return false;
    }
    if (xTaskCreatePinnedToCore(uds_task, "uds_sched", 4096, NULL, 8, &s_uds_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "UDS task create failed");
        atomic_store(&s_running, false);
        if (s_rx_task) {
            /* RX task will exit on the next receive timeout. */
        }
        EventBits_t rx_bits = xEventGroupWaitBits(s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT, pdTRUE, pdTRUE,
                                                  pdMS_TO_TICKS(KOLEOS_CAN_STOP_WAIT_MS));
        if (rx_bits & KOLEOS_CAN_RX_EXIT_BIT) {
            twai_stop();
            twai_driver_uninstall();
            s_rx_task = NULL;
        } else {
            ESP_LOGW(TAG, "RX task still exiting; skipping TWAI uninstall");
        }
        return false;
    }
    ESP_LOGI(TAG, "TWAI 500 kbps on TX=%d RX=%d", KOLEOS_PIN_TWAI_TX, KOLEOS_PIN_TWAI_RX);
    return true;
}

void koleos_can_stop(void)
{
    if (!atomic_load(&s_running)) {
        return;
    }
    atomic_store(&s_running, false);
    if (s_uds_task) {
        xTaskNotifyGive(s_uds_task);
    }
    bool exited = true;
    if (s_exit_evt) {
        EventBits_t bits = xEventGroupWaitBits(
            s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT, pdTRUE, pdTRUE,
            pdMS_TO_TICKS(KOLEOS_CAN_STOP_WAIT_MS));
        if ((bits & (KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT)) !=
            (KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT)) {
            exited = false;
            ESP_LOGW(TAG, "CAN tasks did not exit within %d ms; skipping TWAI uninstall",
                     KOLEOS_CAN_STOP_WAIT_MS);
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(80));
    }
    if (exited) {
        twai_stop();
        twai_driver_uninstall();
        s_rx_task = NULL;
        s_uds_task = NULL;
        ESP_LOGI(TAG, "TWAI stopped and uninstalled");
    }
}

void koleos_can_snapshot(koleos_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!s_mux) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    out->telem = s_telem;
    koleos_fuel_view(&s_fuel, &out->fuel);
    out->last_rx_us = s_telem.last_rx_us;
    uint64_t now = (uint64_t)esp_timer_get_time();
    out->can_alive = (s_telem.last_rx_us != 0) && ((now - s_telem.last_rx_us) < 10000000ull);
    xSemaphoreGive(s_mux);
}

void koleos_can_set_diag(bool enable)
{
    atomic_store(&s_diag, enable);
}

void koleos_can_inject_demo(uint32_t now_ms)
{
    if (!ensure_state() || !s_mux) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    koleos_demo_fill(&s_telem, now_ms);
    apply_fuel_locked(now_ms);
    xSemaphoreGive(s_mux);
}

void koleos_can_apply_imu(const vehicle_telemetry_t *imu_fields)
{
    if (imu_fields == NULL) {
        return;
    }
    if (!ensure_state() || !s_mux) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_telem.lat_g = imu_fields->lat_g;
    s_telem.lon_g = imu_fields->lon_g;
    s_telem.total_g = imu_fields->total_g;
    s_telem.peak_lat_g = imu_fields->peak_lat_g;
    s_telem.peak_lon_g = imu_fields->peak_lon_g;
    s_telem.peak_total_g = imu_fields->peak_total_g;
    s_telem.imu_valid = imu_fields->imu_valid;
    xSemaphoreGive(s_mux);
}
