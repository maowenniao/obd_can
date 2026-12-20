#include "koleos_board.h"

#include "axp2101.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pcf85063a.h"
#include "qmi8658.h"

#include <math.h>
#include <string.h>

static const char *TAG = "koleos_board";

static bool s_display_ready;
static uint8_t s_brightness = 80;
static qmi8658_dev_t s_imu;
static bool s_imu_ready;
static pcf85063a_dev_t s_rtc;
static bool s_rtc_ready;
static axp2101_t s_pmu;
static esp_codec_dev_handle_t s_spk;
static SemaphoreHandle_t s_chime_sem;
static bool s_codec_open;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void chime_task(void *arg)
{
    (void)arg;
    const int sample_rate = 22050;
    const int samples = sample_rate / 8; /* 125 ms */
    int16_t buf[256];

    while (1) {
        if (xSemaphoreTake(s_chime_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (s_spk == NULL) {
            continue;
        }
        if (!s_codec_open) {
            esp_codec_dev_sample_info_t fs = {
                .sample_rate = sample_rate,
                .channel = 1,
                .bits_per_sample = 16,
            };
            if (esp_codec_dev_open(s_spk, &fs) != ESP_OK) {
                ESP_LOGW(TAG, "ES8311 open failed");
                continue;
            }
            s_codec_open = true;
        }
        int written = 0;
        while (written < samples) {
            int n = samples - written;
            if (n > 256) {
                n = 256;
            }
            for (int i = 0; i < n; ++i) {
                float t = (float)(written + i) / (float)sample_rate;
                buf[i] = (int16_t)(sinf(2.0f * (float)M_PI * 880.0f * t) * 12000.0f);
            }
            if (esp_codec_dev_write(s_spk, buf, n * (int)sizeof(int16_t)) != ESP_OK) {
                break;
            }
            written += n;
        }
    }
}

void koleos_board_lock(void)
{
    (void)bsp_display_lock((uint32_t)-1);
}

void koleos_board_unlock(void)
{
    bsp_display_unlock();
}

bool koleos_board_display_ready(void)
{
    return s_display_ready;
}

void koleos_board_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    s_brightness = percent;
    if (s_display_ready) {
        (void)bsp_display_brightness_set(percent);
    }
}

uint8_t koleos_board_brightness(void)
{
    return s_brightness;
}

bool koleos_board_read_attitude(koleos_attitude_t *out)
{
    if (out == NULL) {
        return false;
    }
    out->valid = false;
    out->roll_deg = 0.0f;
    out->pitch_deg = 0.0f;
    if (!s_imu_ready) {
        return false;
    }

    float ax = 0, ay = 0, az = 0;
    if (qmi8658_read_accel(&s_imu, &ax, &ay, &az) != ESP_OK) {
        return false;
    }
    out->roll_deg = atan2f(ay, az) * (180.0f / (float)M_PI);
    out->pitch_deg = atan2f(-ax, sqrtf(ay * ay + az * az)) * (180.0f / (float)M_PI);
    out->valid = true;
    return true;
}

void koleos_board_chime(void)
{
    if (s_chime_sem) {
        xSemaphoreGive(s_chime_sem);
    }
}

void koleos_board_pmu_prepare_sleep(void)
{
    koleos_board_set_brightness(0);
    if (s_spk && s_codec_open) {
        (void)esp_codec_dev_close(s_spk);
        s_codec_open = false;
    }
    (void)axp2101_prepare_sleep(&s_pmu);
}

int koleos_board_hour_local(void)
{
    if (!s_rtc_ready) {
        return -1;
    }
    pcf85063a_datetime_t now = {0};
    if (pcf85063a_get_time_date(&s_rtc, &now) != ESP_OK) {
        return -1;
    }
    if (now.hour > 23) {
        return -1;
    }
    return (int)now.hour;
}

bool koleos_board_init(void)
{
    ESP_LOGI(TAG, "Waveshare ESP32-S3-Touch-AMOLED-1.75 bring-up");
    ESP_LOGI(TAG, "I2C SCL=%d SDA=%d reserved; TWAI TX=%d RX=%d",
             KOLEOS_PIN_I2C_SCL, KOLEOS_PIN_I2C_SDA, KOLEOS_PIN_TWAI_TX, KOLEOS_PIN_TWAI_RX);

    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "Shared I2C init failed");
        return false;
    }

    lv_display_t *disp = bsp_display_start();
    if (disp == NULL) {
        ESP_LOGE(TAG, "CO5300/CST9217 display start failed");
        return false;
    }
    s_display_ready = true;
    koleos_board_set_brightness(80);

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();

    if (axp2101_init(&s_pmu, bus) != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 init failed");
    }

    if (qmi8658_init(&s_imu, bus, QMI8658_ADDRESS_HIGH) == ESP_OK) {
        s_imu_ready = true;
        ESP_LOGI(TAG, "QMI8658 ready");
    } else {
        ESP_LOGW(TAG, "QMI8658 init failed");
    }

    if (pcf85063a_init(&s_rtc, bus, PCF85063A_ADDRESS) == ESP_OK) {
        s_rtc_ready = true;
        ESP_LOGI(TAG, "PCF85063 ready, hour=%d", koleos_board_hour_local());
    } else {
        ESP_LOGW(TAG, "PCF85063 init failed");
    }

    s_spk = bsp_audio_codec_speaker_init();
    if (s_spk == NULL) {
        ESP_LOGW(TAG, "ES8311 speaker init failed");
    } else {
        (void)esp_codec_dev_set_out_vol(s_spk, 70);
        s_chime_sem = xSemaphoreCreateBinary();
        xTaskCreate(chime_task, "chime", 4096, NULL, 4, NULL);
        ESP_LOGI(TAG, "ES8311 speaker ready");
    }

    return true;
}
