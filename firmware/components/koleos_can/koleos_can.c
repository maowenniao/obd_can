#include "koleos_can.h"

#include "koleos_board.h"
#include "koleos_demo.h"

#include "driver/twai.h"
#include "esp_heap_caps.h"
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
#include <stdlib.h>
#include <string.h>

static const char *TAG = "koleos_can";

#define KOLEOS_CAN_RX_EXIT_BIT   BIT0
#define KOLEOS_CAN_UDS_EXIT_BIT  BIT1
#define KOLEOS_CAN_LOG_EXIT_BIT  BIT2
#define KOLEOS_CAN_STOP_WAIT_MS  1000
#define KOLEOS_CAN_LOG_RING_PSRAM 4096u
#define KOLEOS_CAN_LOG_RING_RAM   1024u
#define KOLEOS_CAN_LOG_MAX_MS     180000u /* 3 min safety cap */

typedef struct {
    uint32_t t_ms;
    uint32_t id;
    uint8_t dlc;
    uint8_t data[8];
} koleos_can_log_frame_t;

static _Atomic int s_state_init;
static SemaphoreHandle_t s_mux;
static SemaphoreHandle_t s_life_mux;
static SemaphoreHandle_t s_log_mux;
static EventGroupHandle_t s_exit_evt;
static vehicle_telemetry_t s_telem;
static koleos_fuel_filter_t s_fuel;
static _Atomic bool s_running;
static _Atomic bool s_diag;
static _Atomic bool s_rx_alive;
static _Atomic bool s_uds_alive;
static _Atomic bool s_driver_installed;
static TaskHandle_t s_rx_task;
static TaskHandle_t s_uds_task;

/* Temporary SWC CAN capture state (single producer rx_task -> single consumer log_task). */
static koleos_can_log_frame_t *s_log_ring;
static uint32_t s_log_ring_cap;
static uint32_t s_log_ring_mask;
static _Atomic uint32_t s_log_head;
static _Atomic uint32_t s_log_tail;
static _Atomic uint32_t s_log_frames;
static _Atomic uint32_t s_log_dropped;
static _Atomic uint32_t s_log_start_ms;
static _Atomic bool s_log_active;      /* true while task starting/open/flushing */
static _Atomic bool s_log_capturing;   /* true while rx_task should push to ring */
static _Atomic bool s_log_stop_req;
static _Atomic bool s_log_alive;
static _Atomic bool s_log_err;
static char s_log_filename[16];
static char s_log_status_str[32] = "READY";
static uint32_t s_log_last_dur_ms;
static char s_log_stage[4096];

static bool diag_id(uint32_t id)
{
    switch (id) {
    case KOLEOS_ID_ENGINE:
    case KOLEOS_ID_WHEEL_FRONT:
    case KOLEOS_ID_COOLANT:
    case KOLEOS_ID_ODOMETER:
    case KOLEOS_ID_DISTANCE_TOTAL:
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
    case KOLEOS_UDS_CLUSTER_REQ:
    case KOLEOS_UDS_CLUSTER_RSP:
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

static inline void log_can_capture_push(uint32_t now_ms, uint32_t id,
                                        const uint8_t *data, uint8_t dlc)
{
    if (!atomic_load_explicit(&s_log_capturing, memory_order_acquire) ||
        s_log_ring == NULL || data == NULL) {
        return;
    }
    uint32_t head = atomic_load_explicit(&s_log_head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&s_log_tail, memory_order_acquire);
    if ((head - tail) >= s_log_ring_cap) {
        (void)atomic_fetch_add_explicit(&s_log_dropped, 1u, memory_order_relaxed);
        return;
    }
    koleos_can_log_frame_t *slot = &s_log_ring[head & s_log_ring_mask];
    slot->t_ms = now_ms - atomic_load_explicit(&s_log_start_ms, memory_order_relaxed);
    slot->id = id;
    slot->dlc = dlc;
    memset(slot->data, 0, sizeof(slot->data));
    if (dlc > 0) {
        memcpy(slot->data, data, dlc);
    }
    atomic_store_explicit(&s_log_head, head + 1u, memory_order_release);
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
        uint64_t rx_now_us = (uint64_t)esp_timer_get_time();
        uint32_t now_ms = (uint32_t)(rx_now_us / 1000ull);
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
        log_can_capture_push(now_ms, msg.identifier, msg.data, dlc);

        uint8_t tpms_pos[4] = {0};
        bool have_tpms = false;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        vehicle_telemetry_note_rx(&s_telem, rx_now_us);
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
    atomic_store(&s_rx_alive, false);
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
    atomic_store(&s_uds_alive, false);
    signal_exit(KOLEOS_CAN_UDS_EXIT_BIT);
    vTaskDelete(NULL);
}

static bool ensure_state(void)
{
    int expected = 0;
    if (atomic_load(&s_state_init) == 2) {
        return s_mux != NULL && s_life_mux != NULL && s_exit_evt != NULL;
    }
    if (atomic_compare_exchange_strong(&s_state_init, &expected, 1)) {
        if (!s_mux) {
            s_mux = xSemaphoreCreateMutex();
            if (!s_mux) {
                ESP_LOGE(TAG, "CAN mutex create failed");
                atomic_store(&s_state_init, 0);
                return false;
            }
            vehicle_telemetry_init(&s_telem);
            koleos_fuel_init(&s_fuel);
        }
        if (!s_life_mux) {
            s_life_mux = xSemaphoreCreateMutex();
            if (!s_life_mux) {
                ESP_LOGE(TAG, "CAN lifecycle mutex create failed");
                atomic_store(&s_state_init, 0);
                return false;
            }
        }
        if (!s_log_mux) {
            s_log_mux = xSemaphoreCreateMutex();
            if (!s_log_mux) {
                ESP_LOGE(TAG, "CAN log mutex create failed");
                atomic_store(&s_state_init, 0);
                return false;
            }
        }
        if (!s_exit_evt) {
            s_exit_evt = xEventGroupCreate();
            if (!s_exit_evt) {
                ESP_LOGE(TAG, "CAN exit event group create failed");
                atomic_store(&s_state_init, 0);
                return false;
            }
        }
        atomic_store(&s_state_init, 2);
        return true;
    }
    for (int i = 0; i < 50 && atomic_load(&s_state_init) == 1; ++i) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return atomic_load(&s_state_init) == 2 && s_mux != NULL && s_life_mux != NULL &&
           s_log_mux != NULL && s_exit_evt != NULL;
}

bool koleos_can_start(void)
{
    if (!ensure_state() || s_life_mux == NULL) {
        return false;
    }
    xSemaphoreTake(s_life_mux, portMAX_DELAY);
    if (atomic_load(&s_running)) {
        xSemaphoreGive(s_life_mux);
        return true;
    }
    if (atomic_load(&s_rx_alive) || atomic_load(&s_uds_alive)) {
        ESP_LOGW(TAG, "Previous CAN tasks still exiting; cannot restart TWAI yet");
        xSemaphoreGive(s_life_mux);
        return false;
    }
    s_rx_task = NULL;
    s_uds_task = NULL;
    if (atomic_exchange(&s_driver_installed, false)) {
        (void)twai_stop();
        (void)twai_driver_uninstall();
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
        xSemaphoreGive(s_life_mux);
        return false;
    }
    atomic_store(&s_driver_installed, true);
    if (twai_start() != ESP_OK) {
        ESP_LOGE(TAG, "TWAI start failed");
        (void)twai_driver_uninstall();
        atomic_store(&s_driver_installed, false);
        xSemaphoreGive(s_life_mux);
        return false;
    }

    xEventGroupClearBits(s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT);
    atomic_store(&s_running, true);
    atomic_store(&s_rx_alive, true);
    if (xTaskCreatePinnedToCore(rx_task, "twai_rx", 4096, NULL, 10, &s_rx_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "TWAI RX task create failed");
        atomic_store(&s_rx_alive, false);
        s_rx_task = NULL;
        atomic_store(&s_running, false);
        (void)twai_stop();
        (void)twai_driver_uninstall();
        atomic_store(&s_driver_installed, false);
        xSemaphoreGive(s_life_mux);
        return false;
    }
    atomic_store(&s_uds_alive, true);
    if (xTaskCreatePinnedToCore(uds_task, "uds_sched", 4096, NULL, 8, &s_uds_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "UDS task create failed");
        atomic_store(&s_uds_alive, false);
        s_uds_task = NULL;
        atomic_store(&s_running, false);
        EventBits_t rx_bits = xEventGroupWaitBits(s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT, pdTRUE, pdTRUE,
                                                  pdMS_TO_TICKS(KOLEOS_CAN_STOP_WAIT_MS));
        if ((rx_bits & KOLEOS_CAN_RX_EXIT_BIT) || !atomic_load(&s_rx_alive)) {
            (void)twai_stop();
            (void)twai_driver_uninstall();
            atomic_store(&s_driver_installed, false);
            s_rx_task = NULL;
        } else {
            ESP_LOGW(TAG, "RX task still exiting; skipping TWAI uninstall");
        }
        xSemaphoreGive(s_life_mux);
        return false;
    }
    xSemaphoreGive(s_life_mux);
    ESP_LOGI(TAG, "TWAI 500 kbps on TX=%d RX=%d", KOLEOS_PIN_TWAI_TX, KOLEOS_PIN_TWAI_RX);
    return true;
}

void koleos_can_stop(void)
{
    koleos_can_log_stop();
    if (s_life_mux == NULL && !atomic_load(&s_running) && !atomic_load(&s_driver_installed)) {
        return;
    }
    if (!ensure_state() || s_life_mux == NULL) {
        return;
    }
    xSemaphoreTake(s_life_mux, portMAX_DELAY);
    bool was_running = atomic_exchange(&s_running, false);
    if (was_running) {
        if (s_uds_task != NULL && atomic_load(&s_uds_alive)) {
            xTaskNotifyGive(s_uds_task);
        }
        if (s_exit_evt != NULL && (atomic_load(&s_rx_alive) || atomic_load(&s_uds_alive))) {
            EventBits_t bits = xEventGroupWaitBits(
                s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT, pdTRUE, pdTRUE,
                pdMS_TO_TICKS(KOLEOS_CAN_STOP_WAIT_MS));
            if ((bits & KOLEOS_CAN_RX_EXIT_BIT) || !atomic_load(&s_rx_alive)) {
                s_rx_task = NULL;
            }
            if ((bits & KOLEOS_CAN_UDS_EXIT_BIT) || !atomic_load(&s_uds_alive)) {
                s_uds_task = NULL;
            }
        }
    }
    if (atomic_load(&s_rx_alive) || atomic_load(&s_uds_alive)) {
        ESP_LOGW(TAG, "CAN tasks still exiting (rx=%d uds=%d); skipping TWAI uninstall",
                 atomic_load(&s_rx_alive) ? 1 : 0,
                 atomic_load(&s_uds_alive) ? 1 : 0);
    } else {
        s_rx_task = NULL;
        s_uds_task = NULL;
        if (atomic_exchange(&s_driver_installed, false)) {
            (void)twai_stop();
            (void)twai_driver_uninstall();
            ESP_LOGI(TAG, "TWAI stopped and uninstalled");
        }
    }
    xSemaphoreGive(s_life_mux);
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

static void can_log_set_status(const char *msg, bool is_err)
{
    if (s_log_mux && xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
        snprintf(s_log_status_str, sizeof(s_log_status_str), "%s", msg ? msg : "");
        atomic_store(&s_log_err, is_err);
        xSemaphoreGive(s_log_mux);
    }
}

static void can_log_task(void *arg)
{
    (void)arg;
    FILE *f = NULL;
    char name[16] = {0};
    size_t stage_len = 0u;
    bool write_err = false;

    if (!koleos_board_open_can_log(&f, name, sizeof(name)) || f == NULL) {
        can_log_set_status("ERR: NO SD", true);
        goto done;
    }

    if (s_log_mux && xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
        snprintf(s_log_filename, sizeof(s_log_filename), "%s", name);
        snprintf(s_log_status_str, sizeof(s_log_status_str), "REC %s", name);
        atomic_store(&s_log_err, false);
        s_log_last_dur_ms = 0u;
        xSemaphoreGive(s_log_mux);
    }

    uint32_t start_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000ull);
    atomic_store_explicit(&s_log_head, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_log_tail, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_log_frames, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_log_dropped, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_log_start_ms, start_ms, memory_order_relaxed);
    atomic_store_explicit(&s_log_capturing, true, memory_order_release);

    uint32_t last_flush_ms = start_ms;
    while (true) {
        bool stopping = atomic_load_explicit(&s_log_stop_req, memory_order_acquire);
        uint32_t now_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000ull);
        if (!stopping && (now_ms - start_ms) >= KOLEOS_CAN_LOG_MAX_MS) {
            stopping = true;
            atomic_store_explicit(&s_log_stop_req, true, memory_order_release);
        }
        if (stopping) {
            atomic_store_explicit(&s_log_capturing, false, memory_order_release);
        }

        uint32_t tail = atomic_load_explicit(&s_log_tail, memory_order_relaxed);
        uint32_t head = atomic_load_explicit(&s_log_head, memory_order_acquire);
        uint32_t drained = 0u;

        while (tail != head && drained < 128u) {
            const koleos_can_log_frame_t *fr = &s_log_ring[tail & s_log_ring_mask];
            char line[64];
            int n = snprintf(line, sizeof(line), "%lu,RX,%03lX,%u,",
                             (unsigned long)fr->t_ms, (unsigned long)fr->id, (unsigned)fr->dlc);
            for (uint8_t i = 0; i < fr->dlc && n < (int)sizeof(line) - 4; ++i) {
                n += snprintf(line + n, sizeof(line) - (size_t)n, "%s%02X",
                              i == 0 ? "" : " ", fr->data[i]);
            }
            if (n < (int)sizeof(line) - 2) {
                line[n++] = '\n';
                line[n] = '\0';
            }
            if (stage_len + (size_t)n > sizeof(s_log_stage)) {
                if (fwrite(s_log_stage, 1, stage_len, f) != stage_len) {
                    write_err = true;
                    break;
                }
                stage_len = 0u;
                last_flush_ms = now_ms;
            }
            memcpy(s_log_stage + stage_len, line, (size_t)n);
            stage_len += (size_t)n;
            tail++;
            drained++;
        }

        if (drained > 0u) {
            atomic_store_explicit(&s_log_tail, tail, memory_order_release);
            (void)atomic_fetch_add_explicit(&s_log_frames, drained, memory_order_relaxed);
        }

        if (write_err) {
            atomic_store_explicit(&s_log_capturing, false, memory_order_release);
            break;
        }

        if (stage_len > 0u && (stopping || (now_ms - last_flush_ms) >= 250u)) {
            if (fwrite(s_log_stage, 1, stage_len, f) != stage_len) {
                write_err = true;
                atomic_store_explicit(&s_log_capturing, false, memory_order_release);
                break;
            }
            stage_len = 0u;
            last_flush_ms = now_ms;
        }

        if (stopping && tail == head) {
            break;
        }
        if (drained == 0u) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    uint32_t dur_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000ull) - start_ms;
    uint32_t total_frames = atomic_load_explicit(&s_log_frames, memory_order_relaxed);
    uint32_t total_dropped = atomic_load_explicit(&s_log_dropped, memory_order_relaxed);
    if (!write_err) {
        (void)fprintf(f, "# end frames: %lu, dropped: %lu, duration_ms: %lu\n",
                      (unsigned long)total_frames, (unsigned long)total_dropped,
                      (unsigned long)dur_ms);
    }
    koleos_board_close_can_log(f);
    f = NULL;

    if (s_log_mux && xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_log_last_dur_ms = dur_ms;
        if (write_err) {
            snprintf(s_log_status_str, sizeof(s_log_status_str), "ERR: WRITE FAIL");
            atomic_store(&s_log_err, true);
        } else {
            snprintf(s_log_status_str, sizeof(s_log_status_str), "SAVED %s", name);
            atomic_store(&s_log_err, false);
        }
        xSemaphoreGive(s_log_mux);
    }

done:
    atomic_store_explicit(&s_log_capturing, false, memory_order_release);
    atomic_store_explicit(&s_log_active, false, memory_order_release);
    atomic_store(&s_log_alive, false);
    signal_exit(KOLEOS_CAN_LOG_EXIT_BIT);
    vTaskDelete(NULL);
}

bool koleos_can_log_start(void)
{
    if (!ensure_state() || s_log_mux == NULL || s_exit_evt == NULL) {
        return false;
    }
    xSemaphoreTake(s_log_mux, portMAX_DELAY);
    if (atomic_load(&s_log_active) || atomic_load(&s_log_alive)) {
        xSemaphoreGive(s_log_mux);
        return true;
    }
    if (s_log_ring == NULL) {
        s_log_ring = (koleos_can_log_frame_t *)heap_caps_malloc(
            KOLEOS_CAN_LOG_RING_PSRAM * sizeof(koleos_can_log_frame_t),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_log_ring != NULL) {
            s_log_ring_cap = KOLEOS_CAN_LOG_RING_PSRAM;
        } else {
            s_log_ring = (koleos_can_log_frame_t *)malloc(
                KOLEOS_CAN_LOG_RING_RAM * sizeof(koleos_can_log_frame_t));
            if (s_log_ring != NULL) {
                s_log_ring_cap = KOLEOS_CAN_LOG_RING_RAM;
            }
        }
        if (s_log_ring == NULL) {
            snprintf(s_log_status_str, sizeof(s_log_status_str), "ERR: NO RAM");
            atomic_store(&s_log_err, true);
            xSemaphoreGive(s_log_mux);
            return false;
        }
        s_log_ring_mask = s_log_ring_cap - 1u;
    }

    snprintf(s_log_status_str, sizeof(s_log_status_str), "OPENING SD...");
    s_log_filename[0] = '\0';
    atomic_store(&s_log_err, false);
    atomic_store(&s_log_stop_req, false);
    atomic_store(&s_log_capturing, false);
    atomic_store(&s_log_active, true);
    atomic_store(&s_log_alive, true);
    xEventGroupClearBits(s_exit_evt, KOLEOS_CAN_LOG_EXIT_BIT);

    if (xTaskCreate(can_log_task, "can_log", 6144, NULL, 3, NULL) != pdPASS) {
        atomic_store(&s_log_alive, false);
        atomic_store(&s_log_active, false);
        snprintf(s_log_status_str, sizeof(s_log_status_str), "ERR: TASK");
        atomic_store(&s_log_err, true);
        xSemaphoreGive(s_log_mux);
        return false;
    }
    xSemaphoreGive(s_log_mux);
    return true;
}

void koleos_can_log_request_stop(void)
{
    if (atomic_load(&s_log_active)) {
        atomic_store_explicit(&s_log_stop_req, true, memory_order_release);
    }
}

void koleos_can_log_stop(void)
{
    if (!atomic_load(&s_log_active) && !atomic_load(&s_log_alive)) {
        return;
    }
    atomic_store_explicit(&s_log_stop_req, true, memory_order_release);
    if (s_exit_evt != NULL) {
        (void)xEventGroupWaitBits(s_exit_evt, KOLEOS_CAN_LOG_EXIT_BIT, pdTRUE, pdTRUE,
                                  pdMS_TO_TICKS(3000));
    }
}

bool koleos_can_log_is_active(void)
{
    return atomic_load(&s_log_active) || atomic_load(&s_log_alive);
}

void koleos_can_log_status(koleos_can_log_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->active = atomic_load(&s_log_active);
    out->err = atomic_load(&s_log_err);
    out->frames = atomic_load_explicit(&s_log_frames, memory_order_relaxed);
    out->dropped = atomic_load_explicit(&s_log_dropped, memory_order_relaxed);
    if (atomic_load_explicit(&s_log_capturing, memory_order_acquire)) {
        uint32_t now_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000ull);
        out->duration_ms = now_ms - atomic_load_explicit(&s_log_start_ms, memory_order_relaxed);
    } else {
        out->duration_ms = s_log_last_dur_ms;
    }
    if (s_log_mux && xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        snprintf(out->filename, sizeof(out->filename), "%s", s_log_filename);
        snprintf(out->status, sizeof(out->status), "%s", s_log_status_str);
        xSemaphoreGive(s_log_mux);
    }
}


