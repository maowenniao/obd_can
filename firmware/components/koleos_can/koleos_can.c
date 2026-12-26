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
#include <string.h>

static const char *TAG = "koleos_can";

#define KOLEOS_CAN_RX_EXIT_BIT   BIT0
#define KOLEOS_CAN_UDS_EXIT_BIT  BIT1
#define KOLEOS_CAN_STOP_WAIT_MS  600

#define KOLEOS_CAN_LOG_MAX_FRAMES  131072u /* 128K frames = 2 MB PSRAM */
#define KOLEOS_CAN_WIZ_MAX_FRAMES  262144u /* 256K frames = 4 MB PSRAM (~135 s) */
#define KOLEOS_CAN_LOG_WINDOW_US   60000000ull /* 60 s from speed > 5 km/h */
#define KOLEOS_CAN_LOG_TRIGGER_KMH 5.0f
#define KOLEOS_CAN_LOG_FLAG_TX     0x01u
#define KOLEOS_CAN_LOG_MAX_RETRIES 2u
#define KOLEOS_CAN_WIZ_MAX_STEPS   32u

typedef enum {
    KOLEOS_CAN_LOG_OFF = 0,
    KOLEOS_CAN_LOG_ARMED,
    KOLEOS_CAN_LOG_RECORDING,
    KOLEOS_CAN_LOG_READY,
    KOLEOS_CAN_LOG_FLUSHING,
    KOLEOS_CAN_LOG_DONE
} koleos_can_log_state_t;

typedef struct {
    uint32_t t_ms;
    uint16_t id;
    uint8_t flags;
    uint8_t dlc;
    uint8_t data[8];
} koleos_can_log_rec_t;

static _Atomic int s_state_init;
static SemaphoreHandle_t s_mux;
static EventGroupHandle_t s_exit_evt;
static vehicle_telemetry_t s_telem;
static koleos_fuel_filter_t s_fuel;
static _Atomic bool s_running;
static _Atomic bool s_diag;
static TaskHandle_t s_rx_task;
static TaskHandle_t s_uds_task;
static koleos_can_log_rec_t *s_log_buf;
static uint32_t s_log_cap;
static koleos_can_log_state_t s_log_state = KOLEOS_CAN_LOG_OFF;
static uint32_t s_log_count;
static uint32_t s_log_dropped;
static uint64_t s_log_start_us;
static uint64_t s_log_end_us;
static uint8_t s_log_flush_retries;

typedef struct {
    const char *tag;
    uint32_t start_ms;
    uint32_t end_ms;
} koleos_can_step_rec_t;

static koleos_can_step_rec_t s_log_steps[KOLEOS_CAN_WIZ_MAX_STEPS];
static uint8_t s_log_step_count;
#if CONFIG_KOLEOS_CALIB_WIZARD
typedef struct {
    const char *tag;
    const char *title;
    const char *hint;
} koleos_wiz_step_def_t;

static const koleos_wiz_step_def_t k_wiz_steps[] = {
    {"baseline",     "BASELINE",       "P, belt ON, EPB ON, off"},
    {"seatbelt_off", "UNBUCKLE BELT",  "Driver belt OFF (3s)"},
    {"seatbelt_on",  "BUCKLE BELT",    "Driver belt ON (2s)"},
    {"epb_off",      "RELEASE EPB",    "Brake + EPB OFF (3s)"},
    {"epb_on",       "ENGAGE EPB",     "Pull EPB ON (2s)"},
    {"turn_left",    "LEFT TURN",      "Left blinker ON (3s)"},
    {"turn_right",   "RIGHT TURN",     "Right blinker ON (3s)"},
    {"hazard_on",     "HAZARD ON",      "Press HAZARD btn (3s)"},
    {"hazard_off",    "HAZARD OFF",     "Turn HAZARD OFF (2s)"},
    {"light_auto",    "LIGHT: AUTO",    "Lights to AUTO (2s)"},
    {"light_low",     "LIGHT: LOW",     "Low beam ON (2s)"},
    {"light_high",    "LIGHT: HIGH",    "High beam ON (2s)"},
    {"light_pos",     "LIGHT: POS",     "Position/marker ON (2s)"},
    {"light_off",     "LIGHT: OFF",     "Turn lights OFF (2s)"},
    {"cruise_on",     "CRUISE ON",      "Switch to CRUISE (2s)"},
    {"limiter_on",    "LIMITER ON",     "Switch to LIMITER (2s)"},
    {"cruise_off",    "CRUISE OFF",     "Turn CC/SL OFF (2s)"},
    {"ss_off",        "START-STOP OFF", "Disable Auto S&S (2s)"},
    {"ss_on",         "START-STOP ON",  "Enable Auto S&S (2s)"},
    {"screen_min",    "SCREEN MIN",     "Center screen bright MIN"},
    {"screen_max",    "SCREEN MAX",     "Center screen bright MAX"},
    {"mode_eco",      "MODE: ECO",      "Switch to ECO (2s)"},
    {"mode_comfort",  "MODE: COMFORT",  "Switch to COMFORT (2s)"},
    {"mode_neutral",  "MODE: NEUTRAL",  "Switch to NEUTRAL (2s)"},
    {"mode_sport",    "MODE: SPORT",    "Switch to SPORT (2s)"},
    {"mode_perso",    "MODE: PERSO",    "Switch to PERSO (2s)"},
};
#define KOLEOS_WIZ_STEP_TOTAL ((uint8_t)(sizeof(k_wiz_steps) / sizeof(k_wiz_steps[0])))

static bool s_wiz_active;
static bool s_wiz_saved_done;
static bool s_wiz_saved_ok;
static uint32_t s_wiz_saved_frames;
static uint32_t s_wiz_saved_ms;
static uint8_t s_wiz_step_idx;
static uint64_t s_wiz_step_start_us;
#endif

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

static bool is_wizard_active_locked(void)
{
#if CONFIG_KOLEOS_CALIB_WIZARD
    return s_wiz_active;
#else
    return false;
#endif
}

static void finish_wizard_step_locked(uint64_t now_us)
{
#if CONFIG_KOLEOS_CALIB_WIZARD
    if (s_wiz_active && s_log_step_count > 0u) {
        uint32_t ms = (now_us >= s_log_start_us)
                      ? (uint32_t)((now_us - s_log_start_us) / 1000ull)
                      : 0u;
        s_log_steps[s_log_step_count - 1u].end_ms = ms;
    }
    s_wiz_active = false;
#else
    (void)now_us;
#endif
}

static bool log_record_locked(bool is_tx, uint32_t id, const uint8_t *data,
                              uint8_t dlc, uint64_t now_us)
{
    bool triggered = false;
    if (s_log_buf == NULL || data == NULL) {
        return false;
    }
    if (s_log_state == KOLEOS_CAN_LOG_ARMED) {
        if (is_tx || !s_telem.speed_kmh.valid ||
            s_telem.speed_kmh.value <= KOLEOS_CAN_LOG_TRIGGER_KMH) {
            return false; /* Start the 60 s window once speed exceeds 5 km/h. */
        }
        s_log_start_us = now_us;
        s_log_end_us = now_us;
        s_log_state = KOLEOS_CAN_LOG_RECORDING;
        triggered = true;
    }
    if (s_log_state != KOLEOS_CAN_LOG_RECORDING) {
        return false;
    }
    uint32_t cap = (s_log_cap > 0u) ? s_log_cap : KOLEOS_CAN_LOG_MAX_FRAMES;
    if (!is_wizard_active_locked() &&
        (now_us >= s_log_start_us) && ((now_us - s_log_start_us) >= KOLEOS_CAN_LOG_WINDOW_US)) {
        s_log_end_us = now_us;
        s_log_state = KOLEOS_CAN_LOG_READY;
        return triggered;
    }
    if (s_log_count >= cap) {
        s_log_dropped++;
        s_log_end_us = now_us;
        finish_wizard_step_locked(now_us);
        s_log_state = KOLEOS_CAN_LOG_READY;
        return triggered;
    }
    koleos_can_log_rec_t *r = &s_log_buf[s_log_count++];
    r->t_ms = (now_us >= s_log_start_us) ? (uint32_t)((now_us - s_log_start_us) / 1000ull) : 0u;
    r->id = (uint16_t)(id & 0x7FFu);
    r->flags = is_tx ? KOLEOS_CAN_LOG_FLAG_TX : 0u;
    r->dlc = clamp_dlc(dlc);
    memset(r->data, 0, sizeof(r->data));
    if (r->dlc > 0u) {
        memcpy(r->data, data, r->dlc);
    }
    s_log_end_us = now_us;
    if (s_log_count >= cap) {
        finish_wizard_step_locked(now_us);
        s_log_state = KOLEOS_CAN_LOG_READY;
    }
    return triggered;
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

        uint8_t tpms_pos[4] = {0};
        bool have_tpms = false;
        bool log_triggered = false;
        float trigger_kmh = 0.0f;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        vehicle_telemetry_note_rx(&s_telem, rx_now_us);
        if (!koleos_decode_passive(&s_telem, msg.identifier, msg.data, dlc)) {
            have_tpms = handle_uds_response_locked(msg.identifier, msg.data, dlc, tpms_pos);
        }
        log_triggered = log_record_locked(false, msg.identifier, msg.data, dlc, rx_now_us);
        if (log_triggered) {
            trigger_kmh = s_telem.speed_kmh.value;
        }
        if (msg.identifier == KOLEOS_ID_FUEL) {
            apply_fuel_locked(now_ms);
        } else {
            koleos_fuel_tick(&s_fuel, now_ms);
        }
        vehicle_telemetry_update_trip_max(&s_telem);
        xSemaphoreGive(s_mux);

        if (log_triggered) {
            ESP_LOGI(TAG, "SD CAN logger triggered at %.1f km/h (recording 60 s)",
                     (double)trigger_kmh);
        }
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
        if (twai_transmit(&tx, pdMS_TO_TICKS(20)) == ESP_OK && s_mux) {
            uint64_t tx_now_us = (uint64_t)esp_timer_get_time();
            xSemaphoreTake(s_mux, portMAX_DELAY);
            (void)log_record_locked(true, tx.identifier, tx.data, tx.data_length_code, tx_now_us);
            xSemaphoreGive(s_mux);
        }
        idx = (idx + 1u) % n;
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
    }
    signal_exit(KOLEOS_CAN_UDS_EXIT_BIT);
    vTaskDelete(NULL);
}

static bool ensure_state(void)
{
    int expected = 0;
    if (atomic_load(&s_state_init) == 2) {
        return s_mux != NULL && s_exit_evt != NULL;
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
    return atomic_load(&s_state_init) == 2 && s_mux != NULL && s_exit_evt != NULL;
}

bool koleos_can_start(void)
{
    if (atomic_load(&s_running)) {
        return true;
    }
    if (s_rx_task != NULL || s_uds_task != NULL) {
        ESP_LOGW(TAG, "Previous CAN tasks still exiting; cannot restart TWAI yet");
        return false;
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
        s_rx_task = NULL;
        atomic_store(&s_running, false);
        twai_stop();
        twai_driver_uninstall();
        return false;
    }
    if (xTaskCreatePinnedToCore(uds_task, "uds_sched", 4096, NULL, 8, &s_uds_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "UDS task create failed");
        s_uds_task = NULL;
        atomic_store(&s_running, false);
        EventBits_t rx_bits = xEventGroupWaitBits(s_exit_evt, KOLEOS_CAN_RX_EXIT_BIT, pdTRUE, pdTRUE,
                                                  pdMS_TO_TICKS(1000));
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
        if (bits & KOLEOS_CAN_RX_EXIT_BIT) {
            s_rx_task = NULL;
        }
        if (bits & KOLEOS_CAN_UDS_EXIT_BIT) {
            s_uds_task = NULL;
        }
        if ((bits & (KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT)) !=
            (KOLEOS_CAN_RX_EXIT_BIT | KOLEOS_CAN_UDS_EXIT_BIT)) {
            exited = false;
            ESP_LOGW(TAG, "CAN tasks did not exit within %d ms (bits=0x%lx); skipping TWAI uninstall",
                     KOLEOS_CAN_STOP_WAIT_MS, (unsigned long)bits);
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(80));
        s_rx_task = NULL;
        s_uds_task = NULL;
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

typedef struct {
    const koleos_can_log_rec_t *buf;
    uint32_t count;
    uint32_t dropped;
    uint32_t duration_ms;
    const char *datetime_str;
    const koleos_can_step_rec_t *steps;
    uint8_t step_count;
} can_log_write_ctx_t;

static bool write_can_log_cb(FILE *f, void *arg)
{
    static const char hex[] = "0123456789ABCDEF";
    const can_log_write_ctx_t *ctx = (const can_log_write_ctx_t *)arg;
    const char *dt = (ctx->datetime_str != NULL && ctx->datetime_str[0] != '\0')
                     ? ctx->datetime_str
                     : "unknown";
    char chunk[1024];
    size_t used = 0;
    int ver = (ctx->step_count > 0u) ? 2 : 1;
    int hdr_n = snprintf(chunk, sizeof(chunk),
                         "# koleos_can_log v%d\n"
                         "# datetime: %s\n"
                         "# frames: %lu, dropped: %lu, duration_ms: %lu\n",
                         ver,
                         dt,
                         (unsigned long)ctx->count,
                         (unsigned long)ctx->dropped,
                         (unsigned long)ctx->duration_ms);
    if (hdr_n < 0 || (size_t)hdr_n >= sizeof(chunk)) {
        return false;
    }
    used = (size_t)hdr_n;

    for (uint8_t s = 0; s < ctx->step_count; ++s) {
        char sline[96];
        int sn = snprintf(sline, sizeof(sline), "# step %u: %s %lu..%lu\n",
                          (unsigned)(s + 1u),
                          ctx->steps[s].tag ? ctx->steps[s].tag : "step",
                          (unsigned long)ctx->steps[s].start_ms,
                          (unsigned long)ctx->steps[s].end_ms);
        if (sn < 0 || (size_t)sn >= sizeof(sline)) {
            return false;
        }
        if (used + (size_t)sn > sizeof(chunk)) {
            if (fwrite(chunk, 1, used, f) != used) {
                return false;
            }
            used = 0;
        }
        memcpy(chunk + used, sline, (size_t)sn);
        used += (size_t)sn;
    }

    static const char cols[] = "t_ms,dir,id,dlc,data\n";
    size_t cols_len = sizeof(cols) - 1u;
    if (used + cols_len > sizeof(chunk)) {
        if (fwrite(chunk, 1, used, f) != used) {
            return false;
        }
        used = 0;
    }
    memcpy(chunk + used, cols, cols_len);
    used += cols_len;

    for (uint32_t i = 0; i < ctx->count; ++i) {
        const koleos_can_log_rec_t *r = &ctx->buf[i];
        const char *dir = (r->flags & KOLEOS_CAN_LOG_FLAG_TX) ? "TX" : "RX";
        uint8_t dlc = clamp_dlc(r->dlc);
        char line[64];
        int n = snprintf(line, sizeof(line), "%lu,%s,%03X,%u,",
                         (unsigned long)r->t_ms, dir, (unsigned)r->id, (unsigned)dlc);
        if (n < 0 || (size_t)n + (size_t)dlc * 3u + 2u >= sizeof(line)) {
            return false;
        }
        size_t pos = (size_t)n;
        for (uint8_t j = 0; j < dlc; ++j) {
            if (j > 0) {
                line[pos++] = ' ';
            }
            uint8_t b = r->data[j];
            line[pos++] = hex[(b >> 4) & 0x0Fu];
            line[pos++] = hex[b & 0x0Fu];
        }
        line[pos++] = '\n';

        if (used + pos > sizeof(chunk)) {
            if (fwrite(chunk, 1, used, f) != used) {
                return false;
            }
            used = 0;
        }
        memcpy(chunk + used, line, pos);
        used += pos;
    }
    if (used > 0 && fwrite(chunk, 1, used, f) != used) {
        return false;
    }
    return true;
}

static koleos_can_log_rec_t *alloc_log_buf(uint32_t *out_cap)
{
    uint32_t target = KOLEOS_CAN_LOG_MAX_FRAMES;
#if CONFIG_KOLEOS_CALIB_WIZARD
    target = KOLEOS_CAN_WIZ_MAX_FRAMES;
#endif
    size_t bytes = (size_t)target * sizeof(koleos_can_log_rec_t);
    koleos_can_log_rec_t *mem = (koleos_can_log_rec_t *)heap_caps_malloc(
        bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (mem == NULL && target > KOLEOS_CAN_LOG_MAX_FRAMES) {
        target = KOLEOS_CAN_LOG_MAX_FRAMES;
        bytes = (size_t)target * sizeof(koleos_can_log_rec_t);
        mem = (koleos_can_log_rec_t *)heap_caps_malloc(
            bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (out_cap != NULL) {
        *out_cap = (mem != NULL) ? target : 0u;
    }
    return mem;
}

void koleos_can_log_enable(void)
{
    if (!ensure_state() || !s_mux) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool should_alloc = (s_log_state == KOLEOS_CAN_LOG_OFF);
    xSemaphoreGive(s_mux);
    if (!should_alloc) {
        return;
    }

    uint32_t cap = 0;
    koleos_can_log_rec_t *mem = alloc_log_buf(&cap);
    size_t bytes = (size_t)cap * sizeof(koleos_can_log_rec_t);

    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (s_log_state == KOLEOS_CAN_LOG_OFF) {
        if (mem != NULL) {
            s_log_buf = mem;
            s_log_cap = cap;
            mem = NULL;
            s_log_count = 0;
            s_log_dropped = 0;
            s_log_start_us = 0;
            s_log_end_us = 0;
            s_log_step_count = 0;
            s_log_flush_retries = 0;
            s_log_state = KOLEOS_CAN_LOG_ARMED;
            ESP_LOGI(TAG, "SD CAN logger armed (speed > %.0f km/h, %u frames max, %u KB PSRAM)",
                     (double)KOLEOS_CAN_LOG_TRIGGER_KMH,
                     (unsigned)cap, (unsigned)(bytes / 1024u));
        } else {
            s_log_state = KOLEOS_CAN_LOG_DONE;
            ESP_LOGW(TAG, "PSRAM alloc failed for CAN logger");
        }
    }
    xSemaphoreGive(s_mux);

    if (mem != NULL) {
        free(mem);
    }
}

bool koleos_can_log_ready(void)
{
    if (!s_mux) {
        return false;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool ready = (s_log_state == KOLEOS_CAN_LOG_READY);
    xSemaphoreGive(s_mux);
    return ready;
}

bool koleos_can_log_has_data(void)
{
    if (!s_mux) {
        return false;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool has = (s_log_count > 0u) &&
               (s_log_state == KOLEOS_CAN_LOG_READY || s_log_state == KOLEOS_CAN_LOG_RECORDING);
    xSemaphoreGive(s_mux);
    return has;
}

bool koleos_can_log_flush_sd(const char *datetime_str, bool force)
{
    if (!s_mux) {
        return false;
    }
    koleos_can_log_rec_t *buf = NULL;
    uint32_t saved_cap = 0;
    uint32_t count = 0;
    uint32_t dropped = 0;
    uint32_t dur_ms = 0;
    uint64_t saved_start_us = 0;
    uint64_t saved_end_us = 0;
    koleos_can_step_rec_t steps_copy[KOLEOS_CAN_WIZ_MAX_STEPS];
    uint8_t step_count = 0;

    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool can_flush = (s_log_state == KOLEOS_CAN_LOG_READY) ||
                     (force && s_log_state == KOLEOS_CAN_LOG_RECORDING && s_log_count > 0u);
    if (can_flush && s_log_buf != NULL) {
        buf = s_log_buf;
        saved_cap = s_log_cap;
        count = s_log_count;
        dropped = s_log_dropped;
        saved_start_us = s_log_start_us;
        saved_end_us = s_log_end_us;
        step_count = s_log_step_count;
        if (step_count > 0u) {
            memcpy(steps_copy, s_log_steps, (size_t)step_count * sizeof(koleos_can_step_rec_t));
        }
        if (s_log_end_us >= s_log_start_us) {
            dur_ms = (uint32_t)((s_log_end_us - s_log_start_us) / 1000ull);
        }
        s_log_buf = NULL;
        s_log_cap = 0u;
        s_log_state = KOLEOS_CAN_LOG_FLUSHING;
    }
    xSemaphoreGive(s_mux);

    if (buf == NULL || count == 0u) {
        return false;
    }

    can_log_write_ctx_t ctx = {
        .buf = buf,
        .count = count,
        .dropped = dropped,
        .duration_ms = dur_ms,
        .datetime_str = datetime_str,
        .steps = steps_copy,
        .step_count = step_count,
    };
    char saved_path[64] = {0};
    bool ok = koleos_board_write_sd_can_log(write_can_log_cb, &ctx, saved_path, sizeof(saved_path));
    if (ok) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        s_log_count = 0;
        s_log_dropped = 0;
        s_log_step_count = 0;
        s_log_flush_retries = 0;
        s_log_state = KOLEOS_CAN_LOG_DONE;
#if CONFIG_KOLEOS_CALIB_WIZARD
        if (step_count > 0u) {
            s_wiz_saved_done = true;
            s_wiz_saved_ok = true;
            s_wiz_saved_frames = count;
            s_wiz_saved_ms = dur_ms;
        }
#endif
        xSemaphoreGive(s_mux);
        free(buf);
        ESP_LOGI(TAG, "Saved CAN log to %s (%lu frames, %lu dropped, %lu ms, %u steps)",
                 saved_path, (unsigned long)count, (unsigned long)dropped,
                 (unsigned long)dur_ms, (unsigned)step_count);
        return true;
    }

    bool requeued = false;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (!force && s_log_flush_retries < KOLEOS_CAN_LOG_MAX_RETRIES &&
        s_log_state == KOLEOS_CAN_LOG_FLUSHING && s_log_buf == NULL) {
        s_log_buf = buf;
        s_log_cap = saved_cap;
        buf = NULL;
        s_log_count = count;
        s_log_dropped = dropped;
        s_log_start_us = saved_start_us;
        s_log_end_us = saved_end_us;
        s_log_step_count = step_count;
        if (step_count > 0u) {
            memcpy(s_log_steps, steps_copy, (size_t)step_count * sizeof(koleos_can_step_rec_t));
        }
        s_log_flush_retries++;
        s_log_state = KOLEOS_CAN_LOG_READY;
        requeued = true;
    } else {
        s_log_count = 0;
        s_log_dropped = 0;
        s_log_step_count = 0;
        s_log_state = KOLEOS_CAN_LOG_DONE;
#if CONFIG_KOLEOS_CALIB_WIZARD
        if (step_count > 0u) {
            s_wiz_saved_done = true;
            s_wiz_saved_ok = false;
            s_wiz_saved_frames = count;
            s_wiz_saved_ms = dur_ms;
        }
#endif
    }
    xSemaphoreGive(s_mux);

    if (buf != NULL) {
        free(buf);
    }
    if (requeued) {
        ESP_LOGW(TAG, "SD CAN log save failed; retaining buffer for retry (%lu frames)",
                 (unsigned long)count);
    } else {
        ESP_LOGW(TAG, "Failed to save CAN log to SD card (%lu frames lost)",
                 (unsigned long)count);
    }
    return false;
}

#if CONFIG_KOLEOS_CALIB_WIZARD
uint8_t koleos_can_wizard_step_count(void)
{
    return KOLEOS_WIZ_STEP_TOTAL;
}

const char *koleos_can_wizard_step_title(uint8_t idx)
{
    if (idx >= KOLEOS_WIZ_STEP_TOTAL) {
        return "";
    }
    return k_wiz_steps[idx].title;
}

const char *koleos_can_wizard_step_hint(uint8_t idx)
{
    if (idx >= KOLEOS_WIZ_STEP_TOTAL) {
        return "";
    }
    return k_wiz_steps[idx].hint;
}

bool koleos_can_wizard_start(void)
{
    if (!ensure_state() || !s_mux) {
        return false;
    }

    uint32_t new_cap = 0;
    koleos_can_log_rec_t *mem = NULL;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool busy = (s_log_state == KOLEOS_CAN_LOG_FLUSHING) || s_wiz_active;
    bool need_alloc = (s_log_buf == NULL);
    xSemaphoreGive(s_mux);
    if (busy) {
        return false;
    }
    if (need_alloc) {
        mem = alloc_log_buf(&new_cap);
        if (mem == NULL) {
            ESP_LOGW(TAG, "Wizard PSRAM alloc failed");
            return false;
        }
    }

    uint64_t now_us = (uint64_t)esp_timer_get_time();
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (s_log_state == KOLEOS_CAN_LOG_FLUSHING || s_wiz_active) {
        xSemaphoreGive(s_mux);
        if (mem != NULL) {
            free(mem);
        }
        return false;
    }
    if (s_log_buf == NULL && mem != NULL) {
        s_log_buf = mem;
        s_log_cap = new_cap;
        mem = NULL;
    }
    if (s_log_buf == NULL) {
        xSemaphoreGive(s_mux);
        return false;
    }
    s_log_count = 0;
    s_log_dropped = 0;
    s_log_flush_retries = 0;
    s_log_start_us = now_us;
    s_log_end_us = now_us;
    s_log_step_count = 1u;
    s_log_steps[0].tag = k_wiz_steps[0].tag;
    s_log_steps[0].start_ms = 0u;
    s_log_steps[0].end_ms = 0u;
    s_wiz_active = true;
    s_wiz_saved_done = false;
    s_wiz_saved_ok = false;
    s_wiz_saved_frames = 0u;
    s_wiz_saved_ms = 0u;
    s_wiz_step_idx = 0u;
    s_wiz_step_start_us = now_us;
    s_log_state = KOLEOS_CAN_LOG_RECORDING;
    uint32_t cap = s_log_cap;
    xSemaphoreGive(s_mux);

    if (mem != NULL) {
        free(mem);
    }
    ESP_LOGI(TAG, "Wizard capture started (%u frames max, step 1/%u: %s)",
             (unsigned)cap, (unsigned)KOLEOS_WIZ_STEP_TOTAL, k_wiz_steps[0].tag);
    return true;
}

bool koleos_can_wizard_next(void)
{
    if (!s_mux) {
        return false;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (!s_wiz_active || s_log_state != KOLEOS_CAN_LOG_RECORDING) {
        xSemaphoreGive(s_mux);
        return false;
    }
    uint32_t rel_ms = (now_us >= s_log_start_us)
                      ? (uint32_t)((now_us - s_log_start_us) / 1000ull)
                      : 0u;
    if (s_log_step_count > 0u) {
        s_log_steps[s_log_step_count - 1u].end_ms = rel_ms;
    }
    if ((uint8_t)(s_wiz_step_idx + 1u) >= KOLEOS_WIZ_STEP_TOTAL ||
        s_log_step_count >= KOLEOS_CAN_WIZ_MAX_STEPS) {
        s_wiz_active = false;
        s_log_end_us = now_us;
        s_log_state = (s_log_count > 0u) ? KOLEOS_CAN_LOG_READY : KOLEOS_CAN_LOG_DONE;
        xSemaphoreGive(s_mux);
        ESP_LOGI(TAG, "Wizard capture finished (%u steps, %lu frames)",
                 (unsigned)s_log_step_count, (unsigned long)s_log_count);
        return true;
    }
    s_wiz_step_idx++;
    s_wiz_step_start_us = now_us;
    s_log_steps[s_log_step_count].tag = k_wiz_steps[s_wiz_step_idx].tag;
    s_log_steps[s_log_step_count].start_ms = rel_ms;
    s_log_steps[s_log_step_count].end_ms = rel_ms;
    s_log_step_count++;
    uint8_t step = s_wiz_step_idx;
    xSemaphoreGive(s_mux);
    ESP_LOGI(TAG, "Wizard step %u/%u: %s",
             (unsigned)(step + 1u), (unsigned)KOLEOS_WIZ_STEP_TOTAL, k_wiz_steps[step].tag);
    return true;
}

bool koleos_can_wizard_finish(void)
{
    if (!s_mux) {
        return false;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (!s_wiz_active) {
        xSemaphoreGive(s_mux);
        return false;
    }
    finish_wizard_step_locked(now_us);
    s_log_end_us = now_us;
    s_log_state = (s_log_count > 0u) ? KOLEOS_CAN_LOG_READY : KOLEOS_CAN_LOG_DONE;
    uint32_t count = s_log_count;
    uint8_t steps = s_log_step_count;
    xSemaphoreGive(s_mux);
    ESP_LOGI(TAG, "Wizard capture saved early (%u steps, %lu frames)",
             (unsigned)steps, (unsigned long)count);
    return true;
}

void koleos_can_wizard_cancel(void)
{
    if (!s_mux) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (!s_wiz_active) {
        xSemaphoreGive(s_mux);
        return;
    }
    s_wiz_active = false;
    s_wiz_saved_done = false;
    s_wiz_saved_ok = false;
    s_wiz_step_idx = 0u;
    s_log_step_count = 0u;
    s_log_count = 0u;
    s_log_dropped = 0u;
    s_log_start_us = 0u;
    s_log_end_us = 0u;
    /* Keep PSRAM buffer allocated in ARMED state if user wants to retry or drive. */
    s_log_state = (s_log_buf != NULL) ? KOLEOS_CAN_LOG_ARMED : KOLEOS_CAN_LOG_OFF;
    xSemaphoreGive(s_mux);
    ESP_LOGI(TAG, "Wizard capture canceled");
}

void koleos_can_wizard_status(koleos_can_wizard_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->step_total = KOLEOS_WIZ_STEP_TOTAL;
    if (!s_mux) {
        return;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    xSemaphoreTake(s_mux, portMAX_DELAY);
    out->active = s_wiz_active;
    out->ready = (s_log_state == KOLEOS_CAN_LOG_READY && s_log_step_count > 0u);
    out->flushing = (s_log_state == KOLEOS_CAN_LOG_FLUSHING && s_log_step_count > 0u);
    out->saved_done = s_wiz_saved_done;
    out->saved_ok = s_wiz_saved_ok;
    out->step_idx = s_wiz_step_idx;
    out->frames = s_wiz_saved_done ? s_wiz_saved_frames : s_log_count;
    out->max_frames = (s_log_cap > 0u) ? s_log_cap : KOLEOS_CAN_WIZ_MAX_FRAMES;
    if (s_wiz_active && now_us >= s_log_start_us) {
        out->elapsed_ms = (uint32_t)((now_us - s_log_start_us) / 1000ull);
    } else if (s_wiz_saved_done) {
        out->elapsed_ms = s_wiz_saved_ms;
    } else if (s_log_step_count > 0u && s_log_end_us >= s_log_start_us) {
        out->elapsed_ms = (uint32_t)((s_log_end_us - s_log_start_us) / 1000ull);
    }
    if (s_wiz_active && now_us >= s_wiz_step_start_us) {
        out->step_ms = (uint32_t)((now_us - s_wiz_step_start_us) / 1000ull);
    }
    xSemaphoreGive(s_mux);
}
#endif
