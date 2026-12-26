#include "koleos_imu_math.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf(float v, float lo, float hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

float koleos_imu_raw_to_g(int16_t raw, float lsb_per_g)
{
    if (lsb_per_g <= 0.0f) {
        return 0.0f;
    }
    return (float)raw / lsb_per_g;
}

float koleos_imu_raw_to_g_4g(int16_t raw)
{
    return koleos_imu_raw_to_g(raw, KOLEOS_IMU_LSB_PER_G_4G);
}

float koleos_imu_ema(float prev, float sample, float alpha)
{
    alpha = clampf(alpha, 0.0f, 1.0f);
    return prev + alpha * (sample - prev);
}

float koleos_imu_total_g(float lat_g, float lon_g)
{
    return sqrtf(lat_g * lat_g + lon_g * lon_g);
}

void koleos_imu_clamp_g(float lat_g, float lon_g, float max_g,
                        float *out_lat_g, float *out_lon_g)
{
    float lat = lat_g;
    float lon = lon_g;
    if (!isfinite(lat)) {
        lat = 0.0f;
    }
    if (!isfinite(lon)) {
        lon = 0.0f;
    }
    if (!isfinite(max_g) || max_g < 0.0f) {
        max_g = 0.0f;
    }
    float mag = koleos_imu_total_g(lat, lon);
    if (mag > max_g && mag > 0.0f) {
        float scale = max_g / mag;
        lat *= scale;
        lon *= scale;
    }
    if (out_lat_g) {
        *out_lat_g = lat;
    }
    if (out_lon_g) {
        *out_lon_g = lon;
    }
}

void koleos_imu_filter_init(koleos_imu_filter_t *f)
{
    if (f == NULL) {
        return;
    }
    memset(f, 0, sizeof(*f));
}

static void update_peaks(koleos_imu_filter_t *f)
{
    float alat = fabsf(f->lat_g);
    float alon = fabsf(f->lon_g);
    if (alat > f->peak_lat_g) {
        f->peak_lat_g = alat;
    }
    if (alon > f->peak_lon_g) {
        f->peak_lon_g = alon;
    }
    if (f->total_g > f->peak_total_g) {
        f->peak_total_g = f->total_g;
    }
}

static void publish_vehicle(koleos_imu_filter_t *f, float lat, float lon)
{
    f->lat_g = koleos_imu_ema(f->lat_g, lat, KOLEOS_IMU_EMA_ALPHA);
    f->lon_g = koleos_imu_ema(f->lon_g, lon, KOLEOS_IMU_EMA_ALPHA);
    if (!f->ema_primed) {
        f->lat_g = lat;
        f->lon_g = lon;
        f->ema_primed = true;
    }
    f->total_g = koleos_imu_total_g(f->lat_g, f->lon_g);
    f->valid = true;
    update_peaks(f);
}

void koleos_imu_filter_tare(koleos_imu_filter_t *f)
{
    if (f == NULL) {
        return;
    }
    f->bias_x = f->ema_x;
    f->bias_y = f->ema_y;
    f->bias_z = f->ema_z;
    f->lat_g = 0.0f;
    f->lon_g = 0.0f;
    f->total_g = 0.0f;
    f->tared = true;
    f->auto_tare_done = true;
    f->ema_primed = false;
}

void koleos_imu_filter_reset_peaks(koleos_imu_filter_t *f)
{
    if (f == NULL) {
        return;
    }
    f->peak_lat_g = 0.0f;
    f->peak_lon_g = 0.0f;
    f->peak_total_g = 0.0f;
}

static bool sample_stationary(const koleos_imu_filter_t *f, float ax, float ay, float az)
{
    float mag = sqrtf(ax * ax + ay * ay + az * az);
    if (fabsf(mag - 1.0f) > KOLEOS_IMU_STATIONARY_G) {
        return false;
    }
    if (!f->have_last) {
        return true;
    }
    float dx = ax - f->last_ax;
    float dy = ay - f->last_ay;
    float dz = az - f->last_az;
    return koleos_imu_total_g(dx, dy) <= KOLEOS_IMU_STATIONARY_DELTA &&
           fabsf(dz) <= KOLEOS_IMU_STATIONARY_DELTA;
}

static void maybe_auto_tare(koleos_imu_filter_t *f, float ax, float ay, float az)
{
    if (f->auto_tare_done) {
        return;
    }
    if (!sample_stationary(f, ax, ay, az)) {
        f->auto_count = 0;
        f->auto_sum_x = 0.0f;
        f->auto_sum_y = 0.0f;
        f->auto_sum_z = 0.0f;
        return;
    }
    f->auto_sum_x += ax;
    f->auto_sum_y += ay;
    f->auto_sum_z += az;
    f->auto_count++;
    if (f->auto_count >= KOLEOS_IMU_AUTO_TARE_SAMPLES) {
        float n = (float)f->auto_count;
        f->bias_x = f->auto_sum_x / n;
        f->bias_y = f->auto_sum_y / n;
        f->bias_z = f->auto_sum_z / n;
        f->ema_x = f->bias_x;
        f->ema_y = f->bias_y;
        f->ema_z = f->bias_z;
        f->tared = true;
        f->auto_tare_done = true;
        f->lat_g = 0.0f;
        f->lon_g = 0.0f;
        f->total_g = 0.0f;
        f->ema_primed = false;
    }
}

void koleos_imu_filter_push_g(koleos_imu_filter_t *f, float ax_g, float ay_g, float az_g)
{
    if (f == NULL) {
        return;
    }

    if (!f->have_last) {
        f->ema_x = ax_g;
        f->ema_y = ay_g;
        f->ema_z = az_g;
    } else {
        f->ema_x = koleos_imu_ema(f->ema_x, ax_g, KOLEOS_IMU_EMA_ALPHA);
        f->ema_y = koleos_imu_ema(f->ema_y, ay_g, KOLEOS_IMU_EMA_ALPHA);
        f->ema_z = koleos_imu_ema(f->ema_z, az_g, KOLEOS_IMU_EMA_ALPHA);
    }

    maybe_auto_tare(f, ax_g, ay_g, az_g);

    /* Sensor X -> lateral (right +), sensor Y -> longitudinal (accel +).
     * Independent bias removal cancels dashboard tilt / gravity leak. */
    float lat = f->ema_x - f->bias_x;
    float lon = f->ema_y - f->bias_y;
    publish_vehicle(f, lat, lon);

    f->last_ax = ax_g;
    f->last_ay = ay_g;
    f->last_az = az_g;
    f->have_last = true;
}

void koleos_imu_filter_push_raw(koleos_imu_filter_t *f, int16_t raw_x, int16_t raw_y, int16_t raw_z)
{
    koleos_imu_filter_push_g(f,
                             koleos_imu_raw_to_g_4g(raw_x),
                             koleos_imu_raw_to_g_4g(raw_y),
                             koleos_imu_raw_to_g_4g(raw_z));
}

void koleos_imu_filter_push_vehicle(koleos_imu_filter_t *f, float lat_g, float lon_g)
{
    if (f == NULL) {
        return;
    }
    f->tared = true;
    f->auto_tare_done = true;
    publish_vehicle(f, lat_g, lon_g);
}

void koleos_imu_filter_reading(const koleos_imu_filter_t *f, koleos_imu_reading_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (f == NULL) {
        return;
    }
    out->lat_g = f->lat_g;
    out->lon_g = f->lon_g;
    out->total_g = f->total_g;
    out->peak_lat_g = f->peak_lat_g;
    out->peak_lon_g = f->peak_lon_g;
    out->peak_total_g = f->peak_total_g;
    out->valid = f->valid;
    out->tared = f->tared;
}

void koleos_imu_demo_g(uint32_t now_ms, float *lat_g, float *lon_g)
{
    float t = (float)now_ms / 1000.0f;
    /* Overlapping slow waves: cruise, corner, brake, then a harder hit. */
    float lon = 0.38f * sinf(t * 0.55f) + 0.16f * sinf(t * 1.27f + 0.4f);
    float lat = 0.58f * sinf(t * 0.37f + 0.9f) + 0.22f * sinf(t * 0.19f);
    float burst = 0.55f * sinf(t * 0.21f);
    if (burst > 0.0f) {
        lat += burst * 0.70f;
        lon -= burst * 0.35f;
    } else {
        lon += (-burst) * 0.45f;
    }
    if (lat_g) {
        *lat_g = lat;
    }
    if (lon_g) {
        *lon_g = lon;
    }
}

void koleos_imu_att_cal_init(koleos_imu_att_cal_t *cal)
{
    if (cal == NULL) {
        return;
    }
    cal->ref_x = 0.0f;
    cal->ref_y = 0.0f;
    cal->ref_z = 1.0f;
    cal->calibrated = false;
}

bool koleos_imu_att_cal_set(koleos_imu_att_cal_t *cal, float ax_g, float ay_g, float az_g)
{
    if (cal == NULL || !isfinite(ax_g) || !isfinite(ay_g) || !isfinite(az_g)) {
        return false;
    }
    float mag = sqrtf(ax_g * ax_g + ay_g * ay_g + az_g * az_g);
    if (!isfinite(mag) || mag < 0.5f || mag > 1.5f) {
        return false;
    }
    cal->ref_x = ax_g / mag;
    cal->ref_y = ay_g / mag;
    cal->ref_z = az_g / mag;
    cal->calibrated = true;
    return true;
}

void koleos_imu_att_cal_apply(const koleos_imu_att_cal_t *cal,
                              float ax_g, float ay_g, float az_g,
                              float *out_roll_deg, float *out_pitch_deg)
{
    float rx = ax_g;
    float ry = ay_g;
    float rz = az_g;

    if (cal != NULL && cal->calibrated &&
        isfinite(cal->ref_x) && isfinite(cal->ref_y) && isfinite(cal->ref_z)) {
        float ux = cal->ref_x;
        float uy = cal->ref_y;
        float uz = cal->ref_z;
        float norm = sqrtf(ux * ux + uy * uy + uz * uz);
        if (isfinite(norm) && norm > 0.5f) {
            ux /= norm;
            uy /= norm;
            uz /= norm;
            if (uz <= -0.9999f) {
                /* 180° inverted mount around X axis. */
                rx = ax_g;
                ry = -ay_g;
                rz = -az_g;
            } else {
                float k = 1.0f / (1.0f + uz);
                float dot_xy = ux * ax_g + uy * ay_g;
                rx = ax_g - ux * az_g - k * ux * dot_xy;
                ry = ay_g - uy * az_g - k * uy * dot_xy;
                rz = dot_xy + uz * az_g;
            }
        }
    }

    if (out_roll_deg != NULL) {
        *out_roll_deg = atan2f(ry, rz) * (180.0f / (float)M_PI);
    }
    if (out_pitch_deg != NULL) {
        *out_pitch_deg = atan2f(-rx, sqrtf(ry * ry + rz * rz)) * (180.0f / (float)M_PI);
    }
}
