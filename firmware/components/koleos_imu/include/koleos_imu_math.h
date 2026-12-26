#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* QMI8658 ±4 g full-scale: 32768 LSB / 4 g = 8192 LSB/g. */
#define KOLEOS_IMU_RANGE_G           4.0f
#define KOLEOS_IMU_LSB_PER_G_4G      8192.0f
#define KOLEOS_IMU_EMA_ALPHA         0.22f
#define KOLEOS_IMU_DIAL_MAX_G        1.5f
#define KOLEOS_IMU_AUTO_TARE_SAMPLES 24
#define KOLEOS_IMU_STATIONARY_G      0.08f
#define KOLEOS_IMU_STATIONARY_DELTA  0.035f

typedef struct {
    float lat_g;
    float lon_g;
    float total_g;
    float peak_lat_g;
    float peak_lon_g;
    float peak_total_g;
    bool valid;
    bool tared;
} koleos_imu_reading_t;

typedef struct {
    float bias_x;
    float bias_y;
    float bias_z;
    float ema_x;
    float ema_y;
    float ema_z;
    float lat_g;
    float lon_g;
    float total_g;
    float peak_lat_g;
    float peak_lon_g;
    float peak_total_g;
    float last_ax;
    float last_ay;
    float last_az;
    float auto_sum_x;
    float auto_sum_y;
    float auto_sum_z;
    int auto_count;
    bool ema_primed;
    bool have_last;
    bool tared;
    bool auto_tare_done;
    bool valid;
} koleos_imu_filter_t;

float koleos_imu_raw_to_g(int16_t raw, float lsb_per_g);
float koleos_imu_raw_to_g_4g(int16_t raw);
float koleos_imu_ema(float prev, float sample, float alpha);
float koleos_imu_total_g(float lat_g, float lon_g);
void koleos_imu_clamp_g(float lat_g, float lon_g, float max_g,
                        float *out_lat_g, float *out_lon_g);

void koleos_imu_filter_init(koleos_imu_filter_t *f);
void koleos_imu_filter_tare(koleos_imu_filter_t *f);
void koleos_imu_filter_reset_peaks(koleos_imu_filter_t *f);
void koleos_imu_filter_push_raw(koleos_imu_filter_t *f, int16_t raw_x, int16_t raw_y, int16_t raw_z);
void koleos_imu_filter_push_g(koleos_imu_filter_t *f, float ax_g, float ay_g, float az_g);
void koleos_imu_filter_push_vehicle(koleos_imu_filter_t *f, float lat_g, float lon_g);
void koleos_imu_filter_reading(const koleos_imu_filter_t *f, koleos_imu_reading_t *out);

/* Smooth synthetic lat/lon trajectory for bench demo mode. */
void koleos_imu_demo_g(uint32_t now_ms, float *lat_g, float *lon_g);

/* 3D mounting-angle calibration for P3 pitch/roll attitude meter. */
typedef struct {
    float ref_x;
    float ref_y;
    float ref_z;
    bool calibrated;
} koleos_imu_att_cal_t;

void koleos_imu_att_cal_init(koleos_imu_att_cal_t *cal);
bool koleos_imu_att_cal_set(koleos_imu_att_cal_t *cal, float ax_g, float ay_g, float az_g);
void koleos_imu_att_cal_apply(const koleos_imu_att_cal_t *cal,
                              float ax_g, float ay_g, float az_g,
                              float *out_roll_deg, float *out_pitch_deg);

#ifdef __cplusplus
}
#endif
