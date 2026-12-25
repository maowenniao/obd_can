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
void koleos_can_log_enable(void);
bool koleos_can_log_ready(void);
bool koleos_can_log_has_data(void);
bool koleos_can_log_flush_sd(const char *datetime_str, bool force);

#ifdef __cplusplus
}
#endif
