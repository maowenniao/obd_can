#pragma once

#include "koleos_fuel.h"
#include "koleos_protocol.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    vehicle_telemetry_t telem;
    koleos_fuel_view_t fuel;
    uint64_t last_rx_us;
    bool can_alive;
} koleos_snapshot_t;

bool koleos_can_start(void);
void koleos_can_stop(void);
void koleos_can_snapshot(koleos_snapshot_t *out);
void koleos_can_set_diag(bool enable);
void koleos_can_inject_demo(uint32_t now_ms);
void koleos_can_apply_imu(const vehicle_telemetry_t *imu_fields);

/* Temporary raw CAN RX capture to SD card (SWC001.CSV..SWC999.CSV). */
typedef struct {
    bool active;
    bool err;
    uint32_t frames;
    uint32_t dropped;
    uint32_t duration_ms;
    char filename[16];
    char status[32];
} koleos_can_log_status_t;

bool koleos_can_log_start(void);
void koleos_can_log_request_stop(void);
void koleos_can_log_stop(void);
bool koleos_can_log_is_active(void);
void koleos_can_log_status(koleos_can_log_status_t *out);

#ifdef __cplusplus
}
#endif
