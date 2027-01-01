#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_OTA_SSID_MAX      32
#define KOLEOS_OTA_PASS_MAX      64
#define KOLEOS_OTA_URL_MAX      256
#define KOLEOS_OTA_STATUS_MAX    48
#define KOLEOS_OTA_INFO_MAX      64
#define KOLEOS_OTA_VERSION_MAX   32
#define KOLEOS_OTA_SLOT_MAX      16
#define KOLEOS_OTA_IP_MAX        16
#define KOLEOS_OTA_SCAN_READ_MAX 24
#define KOLEOS_OTA_SCAN_KEEP_MAX 20
#define KOLEOS_OTA_JSON_ESC_MAX  (KOLEOS_OTA_SSID_MAX * 6)
#define KOLEOS_OTA_CANDIDATES_MAX 19
#define KOLEOS_OTA_SD_NAME_MAX   64
#define KOLEOS_OTA_SD_LIST_MAX   48
#define KOLEOS_OTA_SD_JSON_MAX   6144

#define KOLEOS_OTA_URL_EO_COM \
    "https://edgeone.gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_HK_COM \
    "https://hk.gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_MONLOR \
    "https://gh.monlor.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_J8 \
    "https://gh.j8.work/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_CDN_ORG \
    "https://cdn.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_WGETLA \
    "https://wget.la/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_NXNOW \
    "https://gh.nxnow.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_FASTGIT \
    "https://fastgit.cc/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_DPIK \
    "https://gh.dpik.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_EDGEONE \
    "https://edgeone.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_GHORG \
    "https://gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_GHFAST \
    "https://ghfast.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_GHPROXY \
    "https://gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_GHNET \
    "https://ghproxy.net/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_HKGH \
    "https://hk.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_AKAMS \
    "https://github.akams.cn/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin"
#define KOLEOS_OTA_URL_GITHUB \
    "https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin"

typedef enum {
    KOLEOS_OTA_IDLE = 0,
    KOLEOS_OTA_STARTING,
    KOLEOS_OTA_AP_READY,
    KOLEOS_OTA_CONNECTING,
    KOLEOS_OTA_DOWNLOADING,
    KOLEOS_OTA_FLASHING,
    KOLEOS_OTA_REBOOTING,
    KOLEOS_OTA_DONE,
    KOLEOS_OTA_ERROR
} koleos_ota_state_t;

typedef enum {
    KOLEOS_OTA_SRC_AUTO = 0,
    KOLEOS_OTA_SRC_GHFAST,
    KOLEOS_OTA_SRC_GHPROXY,
    KOLEOS_OTA_SRC_GITHUB,
    KOLEOS_OTA_SRC_CUSTOM,
    KOLEOS_OTA_SRC_EDGEONE,
    KOLEOS_OTA_SRC_GHORG,
    KOLEOS_OTA_SRC_GHNET,
    KOLEOS_OTA_SRC_HKGH,
    KOLEOS_OTA_SRC_AKAMS,
    KOLEOS_OTA_SRC_EO_COM,
    KOLEOS_OTA_SRC_HK_COM,
    KOLEOS_OTA_SRC_MONLOR,
    KOLEOS_OTA_SRC_J8,
    KOLEOS_OTA_SRC_CDN_ORG,
    KOLEOS_OTA_SRC_WGETLA,
    KOLEOS_OTA_SRC_NXNOW,
    KOLEOS_OTA_SRC_FASTGIT,
    KOLEOS_OTA_SRC_DPIK,
    KOLEOS_OTA_SRC_COUNT
} koleos_ota_source_t;

bool koleos_ota_ssid_valid(const char *ssid);
bool koleos_ota_sta_password_valid(const char *password);
bool koleos_ota_ap_password_wpa2(const char *password);
bool koleos_ota_url_valid(const char *url);
bool koleos_ota_url_is_https(const char *url);
int koleos_ota_version_cmp(const char *local_v, const char *remote_v);
uint8_t koleos_ota_clamp_progress(int percent);
uint8_t koleos_ota_progress_pct(int written, int total);
bool koleos_ota_state_inhibits_sleep(koleos_ota_state_t state);
bool koleos_ota_transition_ok(koleos_ota_state_t from, koleos_ota_state_t to);
const char *koleos_ota_state_label(koleos_ota_state_t state);
bool koleos_ota_config_ready_for_url(const char *ssid, const char *url);
bool koleos_ota_source_valid(int src);
koleos_ota_source_t koleos_ota_source_next(koleos_ota_source_t src);
const char *koleos_ota_source_label(koleos_ota_source_t src);
void koleos_ota_url_host(const char *url, char *out, size_t out_len);
size_t koleos_ota_build_candidates(koleos_ota_source_t src, const char *custom_url,
                                   const char *default_url,
                                   const char *out[KOLEOS_OTA_CANDIDATES_MAX]);

typedef struct {
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    int rssi;
    bool auth;
} koleos_ota_scan_ap_t;

bool koleos_ota_json_escape(const char *in, char *out, size_t out_len);
size_t koleos_ota_scan_normalize(koleos_ota_scan_ap_t *aps, size_t count, size_t keep_max);
bool koleos_ota_scan_json(const koleos_ota_scan_ap_t *aps, size_t count, char *out, size_t out_len);

typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int min;
    int sec;
    int dotw;
} koleos_ota_datetime_t;

bool koleos_ota_datetime_valid(const koleos_ota_datetime_t *dt);
bool koleos_ota_parse_time_fields(const char *year_s, const char *month_s, const char *day_s,
                                  const char *hour_s, const char *min_s, const char *sec_s,
                                  const char *dotw_s, koleos_ota_datetime_t *out);

typedef enum {
    KOLEOS_TIME_SRC_NONE = 0,
    KOLEOS_TIME_SRC_NTP,
    KOLEOS_TIME_SRC_AP,
} koleos_time_sync_src_t;

typedef enum {
    KOLEOS_TIME_NOT_SYNCED = 0,
    KOLEOS_TIME_SYNCING,
    KOLEOS_TIME_SYNCED_RTC,
    KOLEOS_TIME_SYNCED_NTP,
    KOLEOS_TIME_SYNCED_AP,
} koleos_time_sync_state_t;

koleos_time_sync_state_t koleos_ota_resolve_time_sync(bool rtc_valid, bool time_syncing,
                                                      koleos_time_sync_src_t src);
const char *koleos_ota_time_sync_label(koleos_time_sync_state_t st);
bool koleos_ota_time_is_synced(koleos_time_sync_state_t st);

typedef struct {
    char name[KOLEOS_OTA_SD_NAME_MAX + 1];
    uint32_t size;
} koleos_ota_sd_file_t;

bool koleos_ota_sd_name_valid(const char *name);
bool koleos_ota_url_decode_strict(const char *in, char *out, size_t out_len);
const char *koleos_ota_sd_content_type(const char *name);
void koleos_ota_sd_sort_desc(koleos_ota_sd_file_t *files, size_t count);
bool koleos_ota_sd_list_json(const koleos_ota_sd_file_t *files, size_t count,
                             bool sd_ok, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
