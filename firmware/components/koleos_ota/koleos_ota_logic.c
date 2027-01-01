#include "koleos_ota_logic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_printable_ascii(unsigned char c)
{
    return c >= 0x20 && c <= 0x7E;
}

static bool has_space_or_ctrl(const char *s)
{
    if (s == NULL) {
        return true;
    }
    for (; *s != '\0'; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c <= 0x20 || c == 0x7F) {
            return true;
        }
    }
    return false;
}

bool koleos_ota_ssid_valid(const char *ssid)
{
    size_t n;
    if (ssid == NULL) {
        return false;
    }
    n = strlen(ssid);
    if (n == 0 || n > KOLEOS_OTA_SSID_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        if (!is_printable_ascii((unsigned char)ssid[i])) {
            return false;
        }
    }
    return true;
}

bool koleos_ota_sta_password_valid(const char *password)
{
    size_t n;
    if (password == NULL) {
        return false;
    }
    n = strlen(password);
    if (n == 0) {
        return true; /* open network */
    }
    if (n < 8 || n > 63) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        if (!is_printable_ascii((unsigned char)password[i])) {
            return false;
        }
    }
    return true;
}

bool koleos_ota_ap_password_wpa2(const char *password)
{
    size_t n;
    if (password == NULL) {
        return false;
    }
    n = strlen(password);
    return n >= 8 && n <= 63;
}

bool koleos_ota_url_valid(const char *url)
{
    size_t n;
    const char *host;
    if (url == NULL) {
        return false;
    }
    n = strlen(url);
    if (n < 10 || n > KOLEOS_OTA_URL_MAX) {
        return false;
    }
    if (strncmp(url, "https://", 8) == 0) {
        host = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        host = url + 7;
    } else {
        return false;
    }
    if (host[0] == '\0' || host[0] == '/' || host[0] == ':') {
        return false;
    }
    if (has_space_or_ctrl(url)) {
        return false;
    }
    return true;
}

bool koleos_ota_url_is_https(const char *url)
{
    return url != NULL && strncmp(url, "https://", 8) == 0;
}

uint8_t koleos_ota_clamp_progress(int percent)
{
    if (percent < 0) {
        return 0;
    }
    if (percent > 100) {
        return 100;
    }
    return (uint8_t)percent;
}

uint8_t koleos_ota_progress_pct(int written, int total)
{
    if (written <= 0 || total <= 0) {
        return 0;
    }
    if (written >= total) {
        return 100;
    }
    return (uint8_t)(((int64_t)written * 100) / total);
}

int koleos_ota_version_cmp(const char *local_v, const char *remote_v)
{
    if (local_v == NULL || local_v[0] == '\0') {
        local_v = "0.0.0";
    }
    if (remote_v == NULL || remote_v[0] == '\0') {
        remote_v = "0.0.0";
    }
    if (local_v[0] == 'v' || local_v[0] == 'V') {
        local_v++;
    }
    if (remote_v[0] == 'v' || remote_v[0] == 'V') {
        remote_v++;
    }

    int l_parts[4] = {0};
    int r_parts[4] = {0};
    int l_cnt = 0;
    int r_cnt = 0;

    const char *p = local_v;
    while (*p != '\0' && l_cnt < 4) {
        while (*p != '\0' && (*p < '0' || *p > '9')) {
            p++;
        }
        if (*p == '\0') break;
        int val = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10 + (*p - '0');
            p++;
        }
        l_parts[l_cnt++] = val;
    }

    p = remote_v;
    while (*p != '\0' && r_cnt < 4) {
        while (*p != '\0' && (*p < '0' || *p > '9')) {
            p++;
        }
        if (*p == '\0') break;
        int val = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10 + (*p - '0');
            p++;
        }
        r_parts[r_cnt++] = val;
    }

    for (int i = 0; i < 4; ++i) {
        if (l_parts[i] < r_parts[i]) {
            return -1; /* local is older */
        }
        if (l_parts[i] > r_parts[i]) {
            return 1;  /* local is newer */
        }
    }
    return 0; /* equal */
}

bool koleos_ota_state_inhibits_sleep(koleos_ota_state_t state)
{
    switch (state) {
    case KOLEOS_OTA_STARTING:
    case KOLEOS_OTA_AP_READY:
    case KOLEOS_OTA_CONNECTING:
    case KOLEOS_OTA_DOWNLOADING:
    case KOLEOS_OTA_FLASHING:
    case KOLEOS_OTA_REBOOTING:
        return true;
    case KOLEOS_OTA_IDLE:
    case KOLEOS_OTA_DONE:
    case KOLEOS_OTA_ERROR:
    default:
        return false;
    }
}

bool koleos_ota_transition_ok(koleos_ota_state_t from, koleos_ota_state_t to)
{
    if (from == to) {
        return true;
    }
    if (to == KOLEOS_OTA_ERROR) {
        return from != KOLEOS_OTA_REBOOTING;
    }
    if (to == KOLEOS_OTA_IDLE) {
        return from != KOLEOS_OTA_FLASHING && from != KOLEOS_OTA_REBOOTING;
    }

    switch (from) {
    case KOLEOS_OTA_IDLE:
    case KOLEOS_OTA_DONE:
    case KOLEOS_OTA_ERROR:
        return to == KOLEOS_OTA_STARTING;
    case KOLEOS_OTA_STARTING:
        return to == KOLEOS_OTA_AP_READY || to == KOLEOS_OTA_CONNECTING;
    case KOLEOS_OTA_AP_READY:
        return to == KOLEOS_OTA_FLASHING;
    case KOLEOS_OTA_CONNECTING:
        return to == KOLEOS_OTA_DOWNLOADING;
    case KOLEOS_OTA_DOWNLOADING:
        return to == KOLEOS_OTA_FLASHING || to == KOLEOS_OTA_DONE;
    case KOLEOS_OTA_FLASHING:
        return to == KOLEOS_OTA_REBOOTING || to == KOLEOS_OTA_DONE ||
               to == KOLEOS_OTA_DOWNLOADING;
    case KOLEOS_OTA_REBOOTING:
        return to == KOLEOS_OTA_DONE;
    default:
        return false;
    }
}

const char *koleos_ota_state_label(koleos_ota_state_t state)
{
    switch (state) {
    case KOLEOS_OTA_IDLE: return "IDLE";
    case KOLEOS_OTA_STARTING: return "STARTING";
    case KOLEOS_OTA_AP_READY: return "AP READY";
    case KOLEOS_OTA_CONNECTING: return "CONNECTING";
    case KOLEOS_OTA_DOWNLOADING: return "DOWNLOADING";
    case KOLEOS_OTA_FLASHING: return "FLASHING";
    case KOLEOS_OTA_REBOOTING: return "REBOOTING";
    case KOLEOS_OTA_DONE: return "DONE";
    case KOLEOS_OTA_ERROR: return "ERROR";
    default: return "IDLE";
    }
}

bool koleos_ota_config_ready_for_url(const char *ssid, const char *url)
{
    return koleos_ota_ssid_valid(ssid) && koleos_ota_url_valid(url);
}

bool koleos_ota_source_valid(int src)
{
    return src >= 0 && src < (int)KOLEOS_OTA_SRC_COUNT;
}

koleos_ota_source_t koleos_ota_source_next(koleos_ota_source_t src)
{
    int next = (int)src + 1;
    if (!koleos_ota_source_valid((int)src) || next >= (int)KOLEOS_OTA_SRC_COUNT) {
        return KOLEOS_OTA_SRC_AUTO;
    }
    return (koleos_ota_source_t)next;
}

const char *koleos_ota_source_label(koleos_ota_source_t src)
{
    switch (src) {
    case KOLEOS_OTA_SRC_AUTO: return "AUTO";
    case KOLEOS_OTA_SRC_GHFAST: return "GHFAST";
    case KOLEOS_OTA_SRC_GHPROXY: return "GHPROXY";
    case KOLEOS_OTA_SRC_GITHUB: return "GITHUB";
    case KOLEOS_OTA_SRC_CUSTOM: return "CUSTOM";
    case KOLEOS_OTA_SRC_EDGEONE: return "EDGEONE";
    case KOLEOS_OTA_SRC_GHORG: return "GH-ORG";
    case KOLEOS_OTA_SRC_GHNET: return "GH-NET";
    case KOLEOS_OTA_SRC_HKGH: return "HK-PROXY";
    case KOLEOS_OTA_SRC_AKAMS: return "AKAMS";
    case KOLEOS_OTA_SRC_EO_COM: return "EO-COM";
    case KOLEOS_OTA_SRC_HK_COM: return "HK-COM";
    case KOLEOS_OTA_SRC_MONLOR: return "MONLOR";
    case KOLEOS_OTA_SRC_J8: return "GH-J8";
    case KOLEOS_OTA_SRC_CDN_ORG: return "CDN-ORG";
    case KOLEOS_OTA_SRC_WGETLA: return "WGET-LA";
    case KOLEOS_OTA_SRC_NXNOW: return "NXNOW";
    case KOLEOS_OTA_SRC_FASTGIT: return "FASTGIT";
    case KOLEOS_OTA_SRC_DPIK: return "DPIK";
    default: return "AUTO";
    }
}

void koleos_ota_url_host(const char *url, char *out, size_t out_len)
{
    const char *start;
    size_t n = 0;

    if (out == NULL || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (url == NULL) {
        return;
    }
    if (strncmp(url, "https://", 8) == 0) {
        start = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        start = url + 7;
    } else {
        start = url;
    }
    while (start[n] != '\0' && start[n] != '/' && start[n] != '?' && n + 1 < out_len) {
        out[n] = start[n];
        n++;
    }
    out[n] = '\0';
}

static void push_candidate(const char *out[KOLEOS_OTA_CANDIDATES_MAX], size_t *count,
                           const char *url)
{
    if (url == NULL || !koleos_ota_url_valid(url) || *count >= KOLEOS_OTA_CANDIDATES_MAX) {
        return;
    }
    for (size_t i = 0; i < *count; ++i) {
        if (strcmp(out[i], url) == 0) {
            return;
        }
    }
    out[*count] = url;
    (*count)++;
}

size_t koleos_ota_build_candidates(koleos_ota_source_t src, const char *custom_url,
                                   const char *default_url,
                                   const char *out[KOLEOS_OTA_CANDIDATES_MAX])
{
    size_t n = 0;
    const char *gh = (default_url != NULL && koleos_ota_url_valid(default_url))
                         ? default_url
                         : KOLEOS_OTA_URL_GITHUB;

    if (out == NULL) {
        return 0;
    }
    for (size_t i = 0; i < KOLEOS_OTA_CANDIDATES_MAX; ++i) {
        out[i] = NULL;
    }
    if (!koleos_ota_source_valid((int)src)) {
        src = KOLEOS_OTA_SRC_AUTO;
    }

    switch (src) {
    case KOLEOS_OTA_SRC_EO_COM:
        push_candidate(out, &n, KOLEOS_OTA_URL_EO_COM);
        break;
    case KOLEOS_OTA_SRC_HK_COM:
        push_candidate(out, &n, KOLEOS_OTA_URL_HK_COM);
        break;
    case KOLEOS_OTA_SRC_MONLOR:
        push_candidate(out, &n, KOLEOS_OTA_URL_MONLOR);
        break;
    case KOLEOS_OTA_SRC_J8:
        push_candidate(out, &n, KOLEOS_OTA_URL_J8);
        break;
    case KOLEOS_OTA_SRC_CDN_ORG:
        push_candidate(out, &n, KOLEOS_OTA_URL_CDN_ORG);
        break;
    case KOLEOS_OTA_SRC_WGETLA:
        push_candidate(out, &n, KOLEOS_OTA_URL_WGETLA);
        break;
    case KOLEOS_OTA_SRC_NXNOW:
        push_candidate(out, &n, KOLEOS_OTA_URL_NXNOW);
        break;
    case KOLEOS_OTA_SRC_FASTGIT:
        push_candidate(out, &n, KOLEOS_OTA_URL_FASTGIT);
        break;
    case KOLEOS_OTA_SRC_DPIK:
        push_candidate(out, &n, KOLEOS_OTA_URL_DPIK);
        break;
    case KOLEOS_OTA_SRC_EDGEONE:
        push_candidate(out, &n, KOLEOS_OTA_URL_EDGEONE);
        break;
    case KOLEOS_OTA_SRC_GHORG:
        push_candidate(out, &n, KOLEOS_OTA_URL_GHORG);
        break;
    case KOLEOS_OTA_SRC_GHFAST:
        push_candidate(out, &n, KOLEOS_OTA_URL_GHFAST);
        break;
    case KOLEOS_OTA_SRC_GHPROXY:
        push_candidate(out, &n, KOLEOS_OTA_URL_GHPROXY);
        break;
    case KOLEOS_OTA_SRC_GHNET:
        push_candidate(out, &n, KOLEOS_OTA_URL_GHNET);
        break;
    case KOLEOS_OTA_SRC_HKGH:
        push_candidate(out, &n, KOLEOS_OTA_URL_HKGH);
        break;
    case KOLEOS_OTA_SRC_AKAMS:
        push_candidate(out, &n, KOLEOS_OTA_URL_AKAMS);
        break;
    case KOLEOS_OTA_SRC_GITHUB:
        push_candidate(out, &n, gh);
        break;
    case KOLEOS_OTA_SRC_CUSTOM:
        if (custom_url != NULL && koleos_ota_url_valid(custom_url)) {
            push_candidate(out, &n, custom_url);
        } else {
            push_candidate(out, &n, gh);
        }
        break;
    case KOLEOS_OTA_SRC_AUTO:
    default:
        /* Put a distinct user-saved custom URL first (e.g. self-hosted or LAN). */
        if (custom_url != NULL && koleos_ota_url_valid(custom_url) &&
            strcmp(custom_url, gh) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_GITHUB) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_EO_COM) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_HK_COM) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_MONLOR) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_J8) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_CDN_ORG) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_WGETLA) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_NXNOW) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_FASTGIT) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_DPIK) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_EDGEONE) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_GHORG) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_GHFAST) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_GHPROXY) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_GHNET) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_HKGH) != 0 &&
            strcmp(custom_url, KOLEOS_OTA_URL_AKAMS) != 0) {
            push_candidate(out, &n, custom_url);
        }
        /* Diverse live-verified mirrors first (fastest & independent hosts). */
        push_candidate(out, &n, KOLEOS_OTA_URL_EO_COM);
        push_candidate(out, &n, KOLEOS_OTA_URL_HK_COM);
        push_candidate(out, &n, KOLEOS_OTA_URL_MONLOR);
        push_candidate(out, &n, KOLEOS_OTA_URL_J8);
        push_candidate(out, &n, KOLEOS_OTA_URL_GHPROXY);
        push_candidate(out, &n, KOLEOS_OTA_URL_CDN_ORG);
        push_candidate(out, &n, KOLEOS_OTA_URL_GHORG);
        push_candidate(out, &n, KOLEOS_OTA_URL_HKGH);
        push_candidate(out, &n, KOLEOS_OTA_URL_WGETLA);
        push_candidate(out, &n, KOLEOS_OTA_URL_NXNOW);
        push_candidate(out, &n, KOLEOS_OTA_URL_FASTGIT);
        push_candidate(out, &n, KOLEOS_OTA_URL_GHNET);
        push_candidate(out, &n, KOLEOS_OTA_URL_DPIK);
        /* Regional / legacy backups and GitHub direct last. */
        push_candidate(out, &n, KOLEOS_OTA_URL_EDGEONE);
        push_candidate(out, &n, KOLEOS_OTA_URL_GHFAST);
        push_candidate(out, &n, KOLEOS_OTA_URL_AKAMS);
        push_candidate(out, &n, gh);
        break;
    }
    return n;
}

bool koleos_ota_json_escape(const char *in, char *out, size_t out_len)
{
    size_t w = 0;
    static const char hex[] = "0123456789abcdef";

    if (out == NULL || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    if (in == NULL) {
        return false;
    }
    for (; *in != '\0'; ++in) {
        unsigned char c = (unsigned char)*in;
        char tmp[6];
        size_t n;

        if (c == '"' || c == '\\') {
            tmp[0] = '\\';
            tmp[1] = (char)c;
            n = 2;
        } else if (c < 0x20) {
            tmp[0] = '\\';
            tmp[1] = 'u';
            tmp[2] = '0';
            tmp[3] = '0';
            tmp[4] = hex[(c >> 4) & 0x0F];
            tmp[5] = hex[c & 0x0F];
            n = 6;
        } else {
            tmp[0] = (char)c;
            n = 1;
        }
        if (w + n + 1 > out_len) {
            out[0] = '\0';
            return false;
        }
        memcpy(out + w, tmp, n);
        w += n;
    }
    out[w] = '\0';
    return true;
}

size_t koleos_ota_scan_normalize(koleos_ota_scan_ap_t *aps, size_t count, size_t keep_max)
{
    size_t n = 0;

    if (aps == NULL || count == 0) {
        return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        size_t found;
        if (aps[i].ssid[0] == '\0') {
            continue;
        }
        aps[i].ssid[KOLEOS_OTA_SSID_MAX] = '\0';
        found = n;
        for (size_t j = 0; j < n; ++j) {
            if (strcmp(aps[j].ssid, aps[i].ssid) == 0) {
                found = j;
                break;
            }
        }
        if (found < n) {
            if (aps[i].rssi > aps[found].rssi) {
                aps[found] = aps[i];
            }
            continue;
        }
        if (n != i) {
            aps[n] = aps[i];
        }
        n++;
    }
    for (size_t i = 1; i < n; ++i) {
        koleos_ota_scan_ap_t key = aps[i];
        size_t j = i;
        while (j > 0 && aps[j - 1].rssi < key.rssi) {
            aps[j] = aps[j - 1];
            --j;
        }
        aps[j] = key;
    }
    if (keep_max > 0 && n > keep_max) {
        n = keep_max;
    }
    return n;
}

bool koleos_ota_scan_json(const koleos_ota_scan_ap_t *aps, size_t count, char *out, size_t out_len)
{
    size_t used = 0;

    if (out == NULL || out_len < 3) {
        return false;
    }
    out[0] = '\0';
    if (count > 0 && aps == NULL) {
        return false;
    }
    out[used++] = '[';
    for (size_t i = 0; i < count; ++i) {
        char esc[KOLEOS_OTA_JSON_ESC_MAX + 1];
        char item[KOLEOS_OTA_JSON_ESC_MAX + 48];
        int n;

        if (!koleos_ota_json_escape(aps[i].ssid, esc, sizeof(esc))) {
            out[0] = '\0';
            return false;
        }
        n = snprintf(item, sizeof(item), "%s{\"ssid\":\"%s\",\"rssi\":%d,\"auth\":%s}",
                     i == 0 ? "" : ",", esc, aps[i].rssi, aps[i].auth ? "true" : "false");
        if (n < 0 || (size_t)n >= sizeof(item) || used + (size_t)n + 2 > out_len) {
            out[0] = '\0';
            return false;
        }
        memcpy(out + used, item, (size_t)n);
        used += (size_t)n;
    }
    if (used + 2 > out_len) {
        out[0] = '\0';
        return false;
    }
    out[used++] = ']';
    out[used] = '\0';
    return true;
}

static int max_days_in_month(int year, int month)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int d;
    if (month < 1 || month > 12) {
        return 0;
    }
    d = days[month - 1];
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
        d = 29;
    }
    return d;
}

bool koleos_ota_datetime_valid(const koleos_ota_datetime_t *dt)
{
    int max_d;
    if (dt == NULL) {
        return false;
    }
    if (dt->year < 2024 || dt->year > 2099 ||
        dt->month < 1 || dt->month > 12 ||
        dt->hour < 0 || dt->hour > 23 ||
        dt->min < 0 || dt->min > 59 ||
        dt->sec < 0 || dt->sec > 59 ||
        dt->dotw < 0 || dt->dotw > 6) {
        return false;
    }
    max_d = max_days_in_month(dt->year, dt->month);
    return dt->day >= 1 && dt->day <= max_d;
}

static bool parse_strict_int(const char *s, int *out)
{
    char *end = NULL;
    long val;
    if (s == NULL || s[0] == '\0' || out == NULL) {
        return false;
    }
    val = strtol(s, &end, 10);
    if (end == s || *end != '\0' || val < -100000L || val > 100000L) {
        return false;
    }
    *out = (int)val;
    return true;
}

bool koleos_ota_parse_time_fields(const char *year_s, const char *month_s, const char *day_s,
                                  const char *hour_s, const char *min_s, const char *sec_s,
                                  const char *dotw_s, koleos_ota_datetime_t *out)
{
    koleos_ota_datetime_t dt = {0};
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (!parse_strict_int(year_s, &dt.year) ||
        !parse_strict_int(month_s, &dt.month) ||
        !parse_strict_int(day_s, &dt.day) ||
        !parse_strict_int(hour_s, &dt.hour) ||
        !parse_strict_int(min_s, &dt.min) ||
        !parse_strict_int(sec_s, &dt.sec)) {
        return false;
    }
    if (dotw_s != NULL && dotw_s[0] != '\0') {
        if (!parse_strict_int(dotw_s, &dt.dotw)) {
            return false;
        }
    } else {
        dt.dotw = 0;
    }
    if (!koleos_ota_datetime_valid(&dt)) {
        return false;
    }
    *out = dt;
    return true;
}

koleos_time_sync_state_t koleos_ota_resolve_time_sync(bool rtc_valid, bool time_syncing,
                                                      koleos_time_sync_src_t src)
{
    if (time_syncing) {
        return KOLEOS_TIME_SYNCING;
    }
    if (!rtc_valid) {
        return KOLEOS_TIME_NOT_SYNCED;
    }
    switch (src) {
    case KOLEOS_TIME_SRC_NTP:
        return KOLEOS_TIME_SYNCED_NTP;
    case KOLEOS_TIME_SRC_AP:
        return KOLEOS_TIME_SYNCED_AP;
    case KOLEOS_TIME_SRC_NONE:
    default:
        return KOLEOS_TIME_SYNCED_RTC;
    }
}

const char *koleos_ota_time_sync_label(koleos_time_sync_state_t st)
{
    switch (st) {
    case KOLEOS_TIME_SYNCING:
        return "SYNCING TIME...";
    case KOLEOS_TIME_SYNCED_NTP:
        return "TIME SYNCED - NTP";
    case KOLEOS_TIME_SYNCED_AP:
        return "TIME SYNCED - AP";
    case KOLEOS_TIME_SYNCED_RTC:
        return "TIME SYNCED - RTC";
    case KOLEOS_TIME_NOT_SYNCED:
    default:
        return "TIME NOT SYNCED";
    }
}

bool koleos_ota_time_is_synced(koleos_time_sync_state_t st)
{
    return st == KOLEOS_TIME_SYNCED_RTC ||
           st == KOLEOS_TIME_SYNCED_NTP ||
           st == KOLEOS_TIME_SYNCED_AP;
}

static int sd_hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static bool ascii_ieq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

bool koleos_ota_sd_name_valid(const char *name)
{
    size_t n;
    if (name == NULL || name[0] == '\0' || name[0] == '.') {
        return false;
    }
    if (strstr(name, "..") != NULL) {
        return false;
    }
    n = strlen(name);
    if (n == 0 || n > KOLEOS_OTA_SD_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)name[i];
        bool ok = (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '.' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool koleos_ota_url_decode_strict(const char *in, char *out, size_t out_len)
{
    size_t w = 0;
    if (in == NULL || out == NULL || out_len == 0) {
        if (out != NULL && out_len > 0) {
            out[0] = '\0';
        }
        return false;
    }
    out[0] = '\0';
    for (size_t r = 0; in[r] != '\0'; ++r) {
        unsigned char c;
        if (in[r] == '%') {
            int hi = sd_hex_nibble(in[r + 1]);
            int lo = (hi >= 0) ? sd_hex_nibble(in[r + 2]) : -1;
            if (hi < 0 || lo < 0) {
                out[0] = '\0';
                return false;
            }
            c = (unsigned char)((hi << 4) | lo);
            if (c == 0x00) {
                out[0] = '\0';
                return false;
            }
            r += 2;
        } else {
            c = (unsigned char)in[r];
        }
        if (w + 1 >= out_len) {
            out[0] = '\0';
            return false;
        }
        out[w++] = (char)c;
    }
    out[w] = '\0';
    return true;
}

const char *koleos_ota_sd_content_type(const char *name)
{
    const char *dot;
    if (name == NULL) {
        return "application/octet-stream";
    }
    dot = strrchr(name, '.');
    if (dot == NULL) {
        return "application/octet-stream";
    }
    if (ascii_ieq(dot, ".csv")) {
        return "text/csv; charset=utf-8";
    }
    if (ascii_ieq(dot, ".txt") || ascii_ieq(dot, ".log") || ascii_ieq(dot, ".md")) {
        return "text/plain; charset=utf-8";
    }
    if (ascii_ieq(dot, ".json")) {
        return "application/json; charset=utf-8";
    }
    return "application/octet-stream";
}

void koleos_ota_sd_sort_desc(koleos_ota_sd_file_t *files, size_t count)
{
    if (files == NULL || count < 2) {
        return;
    }
    for (size_t i = 1; i < count; ++i) {
        koleos_ota_sd_file_t key = files[i];
        size_t j = i;
        while (j > 0 && strcmp(files[j - 1].name, key.name) < 0) {
            files[j] = files[j - 1];
            --j;
        }
        files[j] = key;
    }
}

bool koleos_ota_sd_list_json(const koleos_ota_sd_file_t *files, size_t count,
                             bool sd_ok, char *out, size_t out_len)
{
    size_t used = 0;
    int n;

    if (out == NULL || out_len < 32) {
        return false;
    }
    out[0] = '\0';
    if (count > 0 && files == NULL) {
        return false;
    }
    n = snprintf(out, out_len, "{\"ok\":%s,\"files\":[", sd_ok ? "true" : "false");
    if (n < 0 || (size_t)n >= out_len) {
        out[0] = '\0';
        return false;
    }
    used = (size_t)n;
    for (size_t i = 0; i < count; ++i) {
        char esc[KOLEOS_OTA_SD_NAME_MAX * 6 + 1];
        char item[KOLEOS_OTA_SD_NAME_MAX * 6 + 64];
        if (!koleos_ota_json_escape(files[i].name, esc, sizeof(esc))) {
            out[0] = '\0';
            return false;
        }
        n = snprintf(item, sizeof(item), "%s{\"name\":\"%s\",\"size\":%lu}",
                     i == 0 ? "" : ",", esc, (unsigned long)files[i].size);
        if (n < 0 || (size_t)n >= sizeof(item) || used + (size_t)n + 3 > out_len) {
            out[0] = '\0';
            return false;
        }
        memcpy(out + used, item, (size_t)n);
        used += (size_t)n;
    }
    if (used + 3 > out_len) {
        out[0] = '\0';
        return false;
    }
    out[used++] = ']';
    out[used++] = '}';
    out[used] = '\0';
    return true;
}
