#pragma once

#include "koleos_protocol.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void koleos_demo_fill(vehicle_telemetry_t *t, uint32_t now_ms);
void koleos_demo_reset_peaks(void);

#ifdef __cplusplus
}
#endif
