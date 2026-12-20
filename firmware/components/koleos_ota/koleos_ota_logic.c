#include "koleos_ota_logic.h"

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
        return to == KOLEOS_OTA_FLASHING;
    case KOLEOS_OTA_FLASHING:
        return to == KOLEOS_OTA_REBOOTING || to == KOLEOS_OTA_DONE;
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
