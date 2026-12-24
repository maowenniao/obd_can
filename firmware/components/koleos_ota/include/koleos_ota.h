#pragma once

#include "koleos_ota_logic.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    koleos_ota_state_t state;
    koleos_ota_source_t source;
    uint8_t progress;
    bool active;
    bool wifi_on;
    bool time_syncing;
    koleos_time_sync_src_t time_sync_src;
    char version[KOLEOS_OTA_VERSION_MAX];
    char slot[KOLEOS_OTA_SLOT_MAX];
    char status[KOLEOS_OTA_STATUS_MAX];
    char info[KOLEOS_OTA_INFO_MAX];
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    char ip[KOLEOS_OTA_IP_MAX];
    uint32_t wifi_stop_seq;
} koleos_ota_snapshot_t;

bool koleos_ota_init(void);
void koleos_ota_snapshot(koleos_ota_snapshot_t *out);
bool koleos_ota_is_active(void);
koleos_ota_source_t koleos_ota_get_source(void);
void koleos_ota_set_source(koleos_ota_source_t src);
void koleos_ota_cycle_source(void);
void koleos_ota_request_start_ap(void);
void koleos_ota_request_start_url(void);
void koleos_ota_request_time_sync(void);
void koleos_ota_request_stop(void);
void koleos_ota_stop(void);

#ifdef __cplusplus
}
#endif
