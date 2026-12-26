#include "koleos_imu.h"

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "qmi8658.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "koleos_imu";

#define KOLEOS_ATT_CAL_MAGIC 0x4B415431u /* 'KAT1' */

typedef struct {
    uint32_t magic;
    float ref_x;
    float ref_y;
    float ref_z;
} koleos_att_cal_blob_t;

static qmi8658_dev_t s_dev;
static SemaphoreHandle_t s_mux;
static _Atomic bool s_ready;
static koleos_imu_filter_t s_filter;
static koleos_imu_att_cal_t s_att_cal;
static float s_last_ax;
static float s_last_ay;
static float s_last_az;
static bool s_have_accel;
static _Atomic bool s_tare_req;
static _Atomic bool s_peak_req;
static _Atomic bool s_att_cal_req;
static _Atomic bool s_att_clear_req;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void load_att_cal_nvs(koleos_imu_att_cal_t *cal)
{
    koleos_imu_att_cal_init(cal);
    nvs_handle_t h = 0;
    if (nvs_open("koleos", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    koleos_att_cal_blob_t blob;
    size_t len = sizeof(blob);
    if (nvs_get_blob(h, "att_cal", &blob, &len) == ESP_OK &&
        len == sizeof(blob) && blob.magic == KOLEOS_ATT_CAL_MAGIC) {
        if (koleos_imu_att_cal_set(cal, blob.ref_x, blob.ref_y, blob.ref_z)) {
            ESP_LOGI(TAG, "Loaded attitude zero cal (ref=%.3f,%.3f,%.3f)",
                     cal->ref_x, cal->ref_y, cal->ref_z);
        }
    }
    nvs_close(h);
}

static void save_att_cal_nvs(const koleos_imu_att_cal_t *cal)
{
    nvs_handle_t h = 0;
    if (nvs_open("koleos", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (cal != NULL && cal->calibrated) {
        koleos_att_cal_blob_t blob = {
            .magic = KOLEOS_ATT_CAL_MAGIC,
            .ref_x = cal->ref_x,
            .ref_y = cal->ref_y,
            .ref_z = cal->ref_z,
        };
        if (nvs_set_blob(h, "att_cal", &blob, sizeof(blob)) == ESP_OK) {
            (void)nvs_commit(h);
            ESP_LOGI(TAG, "Saved attitude zero cal (ref=%.3f,%.3f,%.3f)",
                     blob.ref_x, blob.ref_y, blob.ref_z);
        }
    } else {
        esp_err_t err = nvs_erase_key(h, "att_cal");
        if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
            (void)nvs_commit(h);
            ESP_LOGI(TAG, "Cleared attitude zero cal");
        }
    }
    nvs_close(h);
}

static bool read_raw(int16_t *rx, int16_t *ry, int16_t *rz)
{
    uint8_t buf[6];
    if (qmi8658_read_register(&s_dev, QMI8658_AX_L, buf, 6) != ESP_OK) {
        return false;
    }
    *rx = (int16_t)((uint16_t)buf[0] | ((uint16_t)buf[1] << 8));
    *ry = (int16_t)((uint16_t)buf[2] | ((uint16_t)buf[3] << 8));
    *rz = (int16_t)((uint16_t)buf[4] | ((uint16_t)buf[5] << 8));
    return true;
}

bool koleos_imu_init(void)
{
    atomic_store(&s_ready, false);
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
        if (s_mux == NULL) {
            ESP_LOGW(TAG, "QMI8658 mutex create failed");
            return false;
        }
    }
    koleos_imu_att_cal_t loaded_cal;
    load_att_cal_nvs(&loaded_cal);

    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_have_accel = false;
    s_last_ax = 0.0f;
    s_last_ay = 0.0f;
    s_last_az = 0.0f;
    koleos_imu_filter_init(&s_filter);
    s_att_cal = loaded_cal;
    xSemaphoreGive(s_mux);

    atomic_store(&s_tare_req, false);
    atomic_store(&s_peak_req, false);
    atomic_store(&s_att_cal_req, false);
    atomic_store(&s_att_clear_req, false);

    /* Shared I2C is already started by the Waveshare BSP. Do not re-init it. */
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGW(TAG, "Shared I2C handle missing; QMI8658 skipped");
        return false;
    }

    if (qmi8658_init(&s_dev, bus, QMI8658_ADDRESS_HIGH) != ESP_OK) {
        ESP_LOGW(TAG, "QMI8658 init failed");
        return false;
    }
    if (qmi8658_set_accel_range(&s_dev, QMI8658_ACCEL_RANGE_4G) != ESP_OK) {
        ESP_LOGW(TAG, "QMI8658 +/-4g range set failed");
        return false;
    }
    (void)qmi8658_set_accel_odr(&s_dev, QMI8658_ACCEL_ODR_250HZ);
    (void)qmi8658_enable_accel(&s_dev, true);
    (void)qmi8658_enable_gyro(&s_dev, true);

    atomic_store(&s_ready, true);
    ESP_LOGI(TAG, "QMI8658 ready on shared I2C, +/-4g");
    return true;
}

bool koleos_imu_ready(void)
{
    return atomic_load(&s_ready);
}

void koleos_imu_request_tare(void)
{
    atomic_store(&s_tare_req, true);
}

void koleos_imu_request_reset_peaks(void)
{
    atomic_store(&s_peak_req, true);
}

void koleos_imu_request_att_cal(void)
{
    atomic_store(&s_att_clear_req, false);
    atomic_store(&s_att_cal_req, true);
}

void koleos_imu_request_att_clear(void)
{
    atomic_store(&s_att_cal_req, false);
    atomic_store(&s_att_clear_req, true);
}

bool koleos_imu_att_calibrated(void)
{
    if (s_mux == NULL) {
        return false;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool cal = s_att_cal.calibrated;
    xSemaphoreGive(s_mux);
    return cal;
}

bool koleos_imu_sample(void)
{
    if (!atomic_load(&s_ready) || s_mux == NULL) {
        return false;
    }

    int16_t rx = 0, ry = 0, rz = 0;
    if (!read_raw(&rx, &ry, &rz)) {
        return false;
    }

    float ax = koleos_imu_raw_to_g_4g(rx);
    float ay = koleos_imu_raw_to_g_4g(ry);
    float az = koleos_imu_raw_to_g_4g(rz);
    bool tare_req = atomic_exchange(&s_tare_req, false);
    bool peak_req = atomic_exchange(&s_peak_req, false);
    bool att_cal_req = atomic_exchange(&s_att_cal_req, false);
    bool att_clear_req = atomic_exchange(&s_att_clear_req, false);
    bool save_nvs = false;
    koleos_imu_att_cal_t cal_to_save;

    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_last_ax = ax;
    s_last_ay = ay;
    s_last_az = az;
    s_have_accel = true;

    if (tare_req) {
        /* Prime EMA with the latest sample so tare uses the current mount. */
        s_filter.ema_x = ax;
        s_filter.ema_y = ay;
        s_filter.ema_z = az;
        koleos_imu_filter_tare(&s_filter);
        koleos_imu_filter_reset_peaks(&s_filter);
    } else if (peak_req) {
        koleos_imu_filter_reset_peaks(&s_filter);
    }

    koleos_imu_filter_push_raw(&s_filter, rx, ry, rz);

    if (att_clear_req) {
        koleos_imu_att_cal_init(&s_att_cal);
        cal_to_save = s_att_cal;
        save_nvs = true;
    } else if (att_cal_req) {
        float cx = s_filter.have_last ? s_filter.ema_x : ax;
        float cy = s_filter.have_last ? s_filter.ema_y : ay;
        float cz = s_filter.have_last ? s_filter.ema_z : az;
        if (koleos_imu_att_cal_set(&s_att_cal, cx, cy, cz)) {
            cal_to_save = s_att_cal;
            save_nvs = true;
        }
    }
    xSemaphoreGive(s_mux);

    if (save_nvs) {
        save_att_cal_nvs(&cal_to_save);
    }
    return true;
}

void koleos_imu_copy_reading(koleos_imu_reading_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_mux == NULL) {
        memset(out, 0, sizeof(*out));
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    koleos_imu_filter_reading(&s_filter, out);
    xSemaphoreGive(s_mux);
}

void koleos_imu_apply_to_telemetry(vehicle_telemetry_t *t)
{
    if (t == NULL) {
        return;
    }
    if (s_mux == NULL) {
        t->imu_valid = false;
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    t->lat_g = s_filter.lat_g;
    t->lon_g = s_filter.lon_g;
    t->total_g = s_filter.total_g;
    t->peak_lat_g = s_filter.peak_lat_g;
    t->peak_lon_g = s_filter.peak_lon_g;
    t->peak_total_g = s_filter.peak_total_g;
    t->imu_valid = s_filter.valid && atomic_load(&s_ready);
    xSemaphoreGive(s_mux);
}

bool koleos_imu_read_accel_g(float *ax, float *ay, float *az)
{
    if (s_mux == NULL) {
        return false;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool have = s_have_accel;
    if (have) {
        if (ax) {
            *ax = s_last_ax;
        }
        if (ay) {
            *ay = s_last_ay;
        }
        if (az) {
            *az = s_last_az;
        }
    }
    xSemaphoreGive(s_mux);
    return have;
}

bool koleos_imu_read_attitude(float *roll_deg, float *pitch_deg)
{
    float ax = 0.0f, ay = 0.0f, az = 0.0f;
    koleos_imu_att_cal_t cal;
    koleos_imu_att_cal_init(&cal);
    if (!atomic_load(&s_ready) || s_mux == NULL) {
        return false;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool have = s_have_accel;
    if (have) {
        ax = s_last_ax;
        ay = s_last_ay;
        az = s_last_az;
    }
    cal = s_att_cal;
    xSemaphoreGive(s_mux);

    if (!have) {
        int16_t rx = 0, ry = 0, rz = 0;
        if (!read_raw(&rx, &ry, &rz)) {
            return false;
        }
        ax = koleos_imu_raw_to_g_4g(rx);
        ay = koleos_imu_raw_to_g_4g(ry);
        az = koleos_imu_raw_to_g_4g(rz);
    }
    koleos_imu_att_cal_apply(&cal, ax, ay, az, roll_deg, pitch_deg);
    return true;
}
