#pragma once

#include "koleos_imu_math.h"
#include "koleos_protocol.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool koleos_imu_init(void);
bool koleos_imu_ready(void);
bool koleos_imu_sample(void);
void koleos_imu_request_tare(void);
void koleos_imu_request_reset_peaks(void);
void koleos_imu_copy_reading(koleos_imu_reading_t *out);
void koleos_imu_apply_to_telemetry(vehicle_telemetry_t *t);
bool koleos_imu_read_accel_g(float *ax, float *ay, float *az);
bool koleos_imu_read_attitude(float *roll_deg, float *pitch_deg);
void koleos_imu_request_att_cal(void);
void koleos_imu_request_att_clear(void);
bool koleos_imu_att_calibrated(void);

#ifdef __cplusplus
}
#endif
