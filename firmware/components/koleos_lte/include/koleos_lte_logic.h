#pragma once

#include "koleos_fuel.h"
#include "koleos_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_LTE_LINE_MAX      512u
#define KOLEOS_LTE_UTC_MAX       32u
#define KOLEOS_LTE_TX_BUF_MAX    512u

/* Alert thresholds with hysteresis (mirrors Koleos II gauge rules + parked 12V safety). */
#define KOLEOS_LTE_ALERT_CVT_HOT_C       105.0f
#define KOLEOS_LTE_ALERT_CVT_CLEAR_C     100.0f
#define KOLEOS_LTE_ALERT_CLT_HOT_C       105.0f
#define KOLEOS_LTE_ALERT_CLT_CLEAR_C     100.0f
#define KOLEOS_LTE_ALERT_TPMS_LOW_BAR    1.90f
#define KOLEOS_LTE_ALERT_TPMS_CLEAR_BAR  2.05f
#define KOLEOS_LTE_ALERT_FUEL_LOW_PCT    15.0f
#define KOLEOS_LTE_ALERT_FUEL_CLEAR_PCT  18.0f
#define KOLEOS_LTE_ALERT_V12_LOW_V       11.8f
#define KOLEOS_LTE_ALERT_V12_CLEAR_V     12.2f

/* CST-8 offset for syncing PCF85063 local RTC from GNSS UTC. */
#define KOLEOS_LTE_RTC_TZ_OFFSET_HOURS   8

typedef enum {
    KOLEOS_GPS_SRC_NONE = 0,
    KOLEOS_GPS_SRC_BDS,
    KOLEOS_GPS_SRC_LBS,
} koleos_gps_src_t;

typedef enum {
    KOLEOS_LTE_RX_NONE = 0,
    KOLEOS_LTE_RX_GPS,
    KOLEOS_LTE_RX_LTE,
} koleos_lte_rx_type_t;

typedef enum {
    KOLEOS_LTE_ALERT_CVT_HOT = 0,
    KOLEOS_LTE_ALERT_CLT_HOT,
    KOLEOS_LTE_ALERT_TPMS_LOW,
    KOLEOS_LTE_ALERT_TPMS_OFFLINE,
    KOLEOS_LTE_ALERT_FUEL_LOW,
    KOLEOS_LTE_ALERT_LOW_BAT_12V,
    KOLEOS_LTE_ALERT_COUNT,
} koleos_lte_alert_code_t;

typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int min;
    int sec;
    int dotw; /* 0=Sunday .. 6=Saturday */
} koleos_lte_datetime_t;

typedef struct {
    bool valid;
    bool fix;
    koleos_gps_src_t src;
    bool lat_valid;
    double lat;
    bool lon_valid;
    double lon;
    bool spd_valid;
    float spd_kmh;
    bool alt_valid;
    float alt_m;
    bool hdg_valid;
    float hdg_deg;
    uint8_t sat;
    bool utc_valid;
    char utc[KOLEOS_LTE_UTC_MAX];
    koleos_lte_datetime_t local_dt;
    bool local_dt_valid;
    uint32_t last_rx_ms;
} koleos_lte_gps_t;

typedef struct {
    bool valid;
    int csq;        /* 0..31, 99 = unknown */
    bool reg;       /* 4G LTE registered */
    bool mqtt;      /* MQTTS broker connected */
    uint32_t qlen;  /* Offline flash queue depth */
    uint32_t last_rx_ms;
} koleos_lte_status_t;

typedef struct {
    koleos_lte_rx_type_t type;
    koleos_lte_gps_t gps;
    koleos_lte_status_t lte;
} koleos_lte_rx_t;

typedef struct {
    char buf[KOLEOS_LTE_LINE_MAX];
    size_t len;
    bool overflow;
} koleos_lte_line_buf_t;

typedef struct {
    koleos_lte_alert_code_t code;
    bool has_val;
    float val;
} koleos_lte_alert_event_t;

typedef struct {
    bool active[KOLEOS_LTE_ALERT_COUNT];
    bool tpms_seen;
} koleos_lte_alert_tracker_t;

/* Streaming byte-to-NDJSON line framer (drops oversized/corrupt lines safely). */
void koleos_lte_line_init(koleos_lte_line_buf_t *lb);
bool koleos_lte_line_push(koleos_lte_line_buf_t *lb, char ch,
                          char *out_line, size_t out_cap, size_t *out_len);

/* Parse one complete NDJSON line from ML307C ("gps" or "lte"). */
bool koleos_lte_parse_line(const char *line, size_t len, uint32_t now_ms,
                           koleos_lte_rx_t *out);

/* Parse ISO-8601 UTC ("2026-12-28T10:15:00Z") and convert to local datetime (CST-8). */
bool koleos_lte_parse_iso_utc_to_local(const char *utc, int tz_offset_hours,
                                       koleos_lte_datetime_t *out);

const char *koleos_gps_src_label(koleos_gps_src_t src);
const char *koleos_lte_alert_code_label(koleos_lte_alert_code_t code);

/* Format NDJSON uplink frames (ESP32-S3 -> ML307C). Each frame ends with '\n'.
 * TPMS arrays are emitted in protocol order [FL, FR, RL, RR].
 * dev_bat_pct: 0..100, or <0 when onboard Li-Po is absent/invalid (emits null). */
int koleos_lte_format_tel(char *out, size_t out_cap, uint32_t seq,
                          const vehicle_telemetry_t *t,
                          const koleos_fuel_view_t *fuel,
                          int dev_bat_pct);
int koleos_lte_format_alert(char *out, size_t out_cap, uint32_t seq,
                            koleos_lte_alert_code_t code,
                            bool has_val, float val);
int koleos_lte_format_trip_end(char *out, size_t out_cap, uint32_t seq,
                               const vehicle_telemetry_t *t);
int koleos_lte_format_pwr(char *out, size_t out_cap, bool park);

/* Edge-triggered alert detector with hysteresis. Returns number of events emitted. */
void koleos_lte_alerts_init(koleos_lte_alert_tracker_t *tr);
size_t koleos_lte_alerts_check(koleos_lte_alert_tracker_t *tr,
                               const vehicle_telemetry_t *t,
                               const koleos_fuel_view_t *fuel,
                               koleos_lte_alert_event_t *out,
                               size_t out_cap);

#ifdef __cplusplus
}
#endif
