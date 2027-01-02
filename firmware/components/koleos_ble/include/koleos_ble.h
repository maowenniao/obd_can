#pragma once

#include "koleos_remote_logic.h"
#include "koleos_traffic_logic.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* BLE GATT peripheral (ESP32-S3 built-in BLE via NimBLE):
 * Device Name : Koleos-HUD
 * Service UUID: 7a8c0001-4b3e-4d1a-9f5c-0b1d2e3f4a5b
 * RX Write    : 7a8c0002-4b3e-4d1a-9f5c-0b1d2e3f4a5b  (Traffic Light + Page Commands)
 * TX Status   : 7a8c0003-4b3e-4d1a-9f5c-0b1d2e3f4a5b  (Read / Notify)
 *
 * BLE Central HOGP Client (concurrent):
 * Automatically connects/bonds to a BLE 5.3 HID over GATT (Service 0x1812) remote
 * control and emits page-switch actions via koleos_ble_pop_remote_action().
 */

typedef enum {
    KOLEOS_BLE_REM_UNPAIRED = 0,
    KOLEOS_BLE_REM_PAIRING,
    KOLEOS_BLE_REM_SEARCHING,
    KOLEOS_BLE_REM_CONNECTING,
    KOLEOS_BLE_REM_READY,
} koleos_ble_remote_state_t;

typedef struct {
    koleos_ble_remote_state_t state;
    bool has_bond;
    bool connected;
    char peer_name[24];
    int8_t last_rssi;
} koleos_ble_remote_info_t;

bool koleos_ble_init(void);
void koleos_ble_stop(void);
void koleos_ble_tick(uint32_t now_ms, bool suppress_preempt, koleos_tl_view_t *out);
void koleos_ble_dismiss_alert(void);
bool koleos_ble_is_connected(void);

bool koleos_ble_pop_remote_action(koleos_remote_action_t *out);
void koleos_ble_dial_haptic(koleos_haptic_kind_t kind);
void koleos_ble_set_dial_cfg(uint16_t cpr, uint16_t step_deg);
void koleos_ble_get_dial_cfg(uint16_t *cpr_out, uint16_t *step_deg_out);
void koleos_ble_start_pair(uint32_t duration_ms); /* 0 -> 60000 ms default */
void koleos_ble_clear_bond(void);
void koleos_ble_get_remote_info(koleos_ble_remote_info_t *out);
void koleos_ble_get_log(char *out, size_t out_cap);
void koleos_ble_clear_log(void);

#ifdef __cplusplus
}
#endif
