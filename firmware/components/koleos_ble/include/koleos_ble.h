#pragma once

#include "koleos_traffic_logic.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* BLE GATT peripheral (ESP32-S3 built-in BLE via NimBLE):
 * Device Name : Koleos-HUD
 * Service UUID: 7a8c0001-4b3e-4d1a-9f5c-0b1d2e3f4a5b
 * RX Write    : 7a8c0002-4b3e-4d1a-9f5c-0b1d2e3f4a5b  (Write / Write No Rsp)
 * TX Status   : 7a8c0003-4b3e-4d1a-9f5c-0b1d2e3f4a5b  (Read / Notify)
 */
bool koleos_ble_init(void);
void koleos_ble_stop(void);
void koleos_ble_tick(uint32_t now_ms, bool suppress_preempt, koleos_tl_view_t *out);
void koleos_ble_dismiss_alert(void);
bool koleos_ble_is_connected(void);

#ifdef __cplusplus
}
#endif
