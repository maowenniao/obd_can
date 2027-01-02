#include "koleos_lte.h"

#include "koleos_board.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include <stdatomic.h>
#include <string.h>

#ifndef CONFIG_KOLEOS_LTE_ENABLE
#define CONFIG_KOLEOS_LTE_ENABLE 1
#endif
#ifndef CONFIG_KOLEOS_LTE_TX_GPIO
#define CONFIG_KOLEOS_LTE_TX_GPIO 43
#endif
#ifndef CONFIG_KOLEOS_LTE_RX_GPIO
#define CONFIG_KOLEOS_LTE_RX_GPIO 44
#endif
#ifndef CONFIG_KOLEOS_LTE_PWRKEY_GPIO
#define CONFIG_KOLEOS_LTE_PWRKEY_GPIO 16
#endif
#ifndef CONFIG_KOLEOS_LTE_BAUD
#define CONFIG_KOLEOS_LTE_BAUD 115200
#endif
#ifndef CONFIG_KOLEOS_LTE_TEL_INTERVAL_MS
#define CONFIG_KOLEOS_LTE_TEL_INTERVAL_MS 1500
#endif

static const char *TAG = "koleos_lte";

#define LTE_UART_PORT          UART_NUM_1
#define LTE_UART_RX_BUF_BYTES  2048
#define LTE_UART_TX_BUF_BYTES  1024
#define LTE_RTC_RESYNC_MS      (6u * 3600u * 1000u)

static SemaphoreHandle_t s_mux;
static TaskHandle_t s_rx_task;
static _Atomic bool s_running;
static _Atomic bool s_ready;

static koleos_lte_gps_t s_gps;
static koleos_lte_status_t s_lte;
static koleos_lte_alert_tracker_t s_alerts;

static uint32_t s_seq = 1u;
static uint32_t s_last_tel_ms;
static uint32_t s_last_rtc_sync_ms;
static bool s_rtc_synced_once;
static bool s_sent_run_pwr;
static bool s_sent_park_pwr;
static uint32_t s_tx_tel_count;
static uint32_t s_tx_evt_count;
static uint32_t s_rx_line_count;

static uint32_t now_ms_u32(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool uart_write_line(const char *line, int len)
{
    if (!atomic_load(&s_ready) || line == NULL || len <= 0) {
        return false;
    }
    int written = uart_write_bytes(LTE_UART_PORT, line, (size_t)len);
    return (written == len);
}

static void lte_rx_task(void *arg)
{
    (void)arg;
    koleos_lte_line_buf_t lb;
    koleos_lte_line_init(&lb);
    uint8_t chunk[128];
    char line[KOLEOS_LTE_LINE_MAX];
    koleos_gps_src_t prev_src = KOLEOS_GPS_SRC_NONE;
    bool prev_fix = false;
    bool prev_mqtt = false;

    while (atomic_load(&s_running)) {
        int n = uart_read_bytes(LTE_UART_PORT, chunk, sizeof(chunk), pdMS_TO_TICKS(100));
        if (n <= 0) {
            continue;
        }
        uint32_t t = now_ms_u32();
        for (int i = 0; i < n; ++i) {
            size_t line_len = 0u;
            if (!koleos_lte_line_push(&lb, (char)chunk[i], line, sizeof(line), &line_len)) {
                continue;
            }
            koleos_lte_rx_t rx;
            if (!koleos_lte_parse_line(line, line_len, t, &rx)) {
                continue;
            }
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                s_rx_line_count++;
                if (rx.type == KOLEOS_LTE_RX_GPS) {
                    s_gps = rx.gps;
                    if (rx.gps.fix != prev_fix || rx.gps.src != prev_src) {
                        prev_fix = rx.gps.fix;
                        prev_src = rx.gps.src;
                        ESP_LOGI(TAG, "GNSS fix=%d src=%s sat=%u lat=%.5f lon=%.5f",
                                 rx.gps.fix ? 1 : 0,
                                 koleos_gps_src_label(rx.gps.src),
                                 (unsigned)rx.gps.sat,
                                 rx.gps.lat_valid ? rx.gps.lat : 0.0,
                                 rx.gps.lon_valid ? rx.gps.lon : 0.0);
                    }
                } else if (rx.type == KOLEOS_LTE_RX_LTE) {
                    s_lte = rx.lte;
                    if (rx.lte.mqtt != prev_mqtt) {
                        prev_mqtt = rx.lte.mqtt;
                        ESP_LOGI(TAG, "LTE csq=%d reg=%d mqtt=%d qlen=%u",
                                 rx.lte.csq, rx.lte.reg ? 1 : 0,
                                 rx.lte.mqtt ? 1 : 0, (unsigned)rx.lte.qlen);
                    }
                }
                xSemaphoreGive(s_mux);
            }
        }
    }

    s_rx_task = NULL;
    vTaskDelete(NULL);
}

#if CONFIG_KOLEOS_LTE_PWRKEY_PULSE
static void pulse_pwrkey(void)
{
    const int pin = CONFIG_KOLEOS_LTE_PWRKEY_GPIO;
    if (pin < 0) {
        return;
    }
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << (uint32_t)pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
#if CONFIG_KOLEOS_LTE_PWRKEY_ACTIVE_HIGH
    gpio_set_level((gpio_num_t)pin, 1);
    vTaskDelay(pdMS_TO_TICKS(1300));
    gpio_set_level((gpio_num_t)pin, 0);
#else
    gpio_set_level((gpio_num_t)pin, 0);
    vTaskDelay(pdMS_TO_TICKS(1300));
    gpio_set_level((gpio_num_t)pin, 1);
#endif
    ESP_LOGI(TAG, "Pulsed ML307C PWRKEY on GPIO %d", pin);
}
#endif

bool koleos_lte_init(void)
{
#if !CONFIG_KOLEOS_LTE_ENABLE
    ESP_LOGI(TAG, "ML307C LTE UART disabled in Kconfig");
    return false;
#else
    if (atomic_load(&s_ready)) {
        return true;
    }
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
        if (s_mux == NULL) {
            return false;
        }
    }

    memset(&s_gps, 0, sizeof(s_gps));
    memset(&s_lte, 0, sizeof(s_lte));
    s_lte.csq = 99;
    koleos_lte_alerts_init(&s_alerts);
    s_seq = 1u;
    s_last_tel_ms = 0u;
    s_last_rtc_sync_ms = 0u;
    s_rtc_synced_once = false;
    s_sent_run_pwr = false;
    s_sent_park_pwr = false;
    s_tx_tel_count = 0u;
    s_tx_evt_count = 0u;
    s_rx_line_count = 0u;

    const uart_config_t cfg = {
        .baud_rate = CONFIG_KOLEOS_LTE_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(LTE_UART_PORT, LTE_UART_RX_BUF_BYTES,
                                        LTE_UART_TX_BUF_BYTES, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }
    err = uart_param_config(LTE_UART_PORT, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(err));
        (void)uart_driver_delete(LTE_UART_PORT);
        return false;
    }
    err = uart_set_pin(LTE_UART_PORT,
                       CONFIG_KOLEOS_LTE_TX_GPIO,
                       CONFIG_KOLEOS_LTE_RX_GPIO,
                       UART_PIN_NO_CHANGE,
                       UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(err));
        (void)uart_driver_delete(LTE_UART_PORT);
        return false;
    }

#if CONFIG_KOLEOS_LTE_PWRKEY_PULSE
    pulse_pwrkey();
#endif

    atomic_store(&s_ready, true);
    atomic_store(&s_running, true);
    BaseType_t ok = xTaskCreatePinnedToCore(lte_rx_task, "lte_rx", 6144, NULL, 4, &s_rx_task, 0);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create lte_rx task");
        atomic_store(&s_running, false);
        atomic_store(&s_ready, false);
        (void)uart_driver_delete(LTE_UART_PORT);
        return false;
    }

    ESP_LOGI(TAG, "ML307C UART1 ready (TX=GPIO%d RX=GPIO%d baud=%d interval=%dms)",
             CONFIG_KOLEOS_LTE_TX_GPIO, CONFIG_KOLEOS_LTE_RX_GPIO,
             CONFIG_KOLEOS_LTE_BAUD, CONFIG_KOLEOS_LTE_TEL_INTERVAL_MS);
    return true;
#endif
}

void koleos_lte_stop(void)
{
    if (!atomic_exchange(&s_ready, false)) {
        return;
    }
    atomic_store(&s_running, false);
    for (int i = 0; i < 25 && s_rx_task != NULL; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    (void)uart_wait_tx_done(LTE_UART_PORT, pdMS_TO_TICKS(150));
    (void)uart_driver_delete(LTE_UART_PORT);
    ESP_LOGI(TAG, "ML307C UART1 stopped");
}

void koleos_lte_tick(uint32_t now_ms, const koleos_snapshot_t *snap,
                     bool engine_running, int dev_bat_pct,
                     uint32_t rtc_date_ymd, bool input_busy)
{
    if (!atomic_load(&s_ready) || snap == NULL) {
        return;
    }

    char tx[KOLEOS_LTE_TX_BUF_MAX];

    /* Notify ML307C when entering active driving mode. */
    if (engine_running && !s_sent_run_pwr) {
        int n = koleos_lte_format_pwr(tx, sizeof(tx), false);
        if (n > 0 && uart_write_line(tx, n)) {
            s_sent_run_pwr = true;
            s_sent_park_pwr = false;
        }
    }

    /* Emit edge-triggered alerts immediately. */
    koleos_lte_alert_event_t evts[KOLEOS_LTE_ALERT_COUNT];
    size_t evt_n = koleos_lte_alerts_check(&s_alerts, &snap->telem, &snap->fuel,
                                           evts, KOLEOS_LTE_ALERT_COUNT);
    for (size_t i = 0; i < evt_n; ++i) {
        int n = koleos_lte_format_alert(tx, sizeof(tx), s_seq++,
                                        evts[i].code, evts[i].has_val, evts[i].val);
        if (n > 0 && uart_write_line(tx, n)) {
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
                s_tx_evt_count++;
                xSemaphoreGive(s_mux);
            }
            ESP_LOGW(TAG, "Sent LTE alert: %s", koleos_lte_alert_code_label(evts[i].code));
        }
    }

    /* Periodic telemetry frame while driving. */
    const uint32_t interval_ms = (uint32_t)CONFIG_KOLEOS_LTE_TEL_INTERVAL_MS;
    if (engine_running && (s_last_tel_ms == 0u || (now_ms - s_last_tel_ms) >= interval_ms)) {
        int n = koleos_lte_format_tel(tx, sizeof(tx), s_seq++, &snap->telem,
                                      &snap->fuel, dev_bat_pct);
        if (n > 0 && uart_write_line(tx, n)) {
            s_last_tel_ms = now_ms;
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
                s_tx_tel_count++;
                xSemaphoreGive(s_mux);
            }
        }
    }

    /* Opportunistic PCF85063 RTC sync from GNSS UTC (converted to CST-8).
     * Never touch shared I2C GPIO 14/15 while a CST9217 touch swipe is active. */
    bool need_sync = (rtc_date_ymd == 0u) ||
                     !s_rtc_synced_once ||
                     ((now_ms - s_last_rtc_sync_ms) >= LTE_RTC_RESYNC_MS);
    if (!input_busy && need_sync && s_mux != NULL &&
        xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        koleos_lte_datetime_t dt = s_gps.local_dt;
        bool dt_ok = s_gps.valid && s_gps.local_dt_valid &&
                     (now_ms - s_gps.last_rx_ms) <= 10000u;
        xSemaphoreGive(s_mux);

        if (dt_ok && koleos_board_set_datetime(dt.year, dt.month, dt.day,
                                               dt.hour, dt.min, dt.sec, dt.dotw)) {
            s_rtc_synced_once = true;
            s_last_rtc_sync_ms = now_ms;
            ESP_LOGI(TAG, "RTC synced from GNSS UTC (CST-8): %04d-%02d-%02d %02d:%02d:%02d",
                     dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec);
        }
    }
}

void koleos_lte_send_trip_end_and_park(const vehicle_telemetry_t *t)
{
    if (!atomic_load(&s_ready) || s_sent_park_pwr) {
        return;
    }
    char tx[KOLEOS_LTE_TX_BUF_MAX];
    if (t != NULL) {
        int n = koleos_lte_format_trip_end(tx, sizeof(tx), s_seq++, t);
        if (n > 0 && uart_write_line(tx, n)) {
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
                s_tx_evt_count++;
                xSemaphoreGive(s_mux);
            }
            ESP_LOGI(TAG, "Sent trip_end event to ML307C");
        }
    }
    int n_pwr = koleos_lte_format_pwr(tx, sizeof(tx), true);
    if (n_pwr > 0 && uart_write_line(tx, n_pwr)) {
        s_sent_park_pwr = true;
        s_sent_run_pwr = false;
        ESP_LOGI(TAG, "Sent park mode command to ML307C");
    }
    (void)uart_wait_tx_done(LTE_UART_PORT, pdMS_TO_TICKS(200));
}

void koleos_lte_get_snapshot(koleos_lte_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->ready = atomic_load(&s_ready);
    out->lte.csq = 99;
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        out->gps = s_gps;
        out->lte = s_lte;
        out->tx_tel_count = s_tx_tel_count;
        out->tx_evt_count = s_tx_evt_count;
        out->rx_line_count = s_rx_line_count;
        xSemaphoreGive(s_mux);
    }
}
