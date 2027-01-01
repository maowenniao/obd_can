#pragma once

#include "axp2101_decode.h"
#include "koleos_companion.h"
#include "koleos_stats.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Waveshare ESP32-S3-Touch-AMOLED-1.75 pin map.
 * GPIO 14/15 are the shared I2C bus and MUST NOT be reused for TWAI.
 */
#define KOLEOS_LCD_W            466
#define KOLEOS_LCD_H            466
#define KOLEOS_PIN_LCD_D0       4
#define KOLEOS_PIN_LCD_D1       5
#define KOLEOS_PIN_LCD_D2       6
#define KOLEOS_PIN_LCD_D3       7
#define KOLEOS_PIN_LCD_CS       12
#define KOLEOS_PIN_LCD_TE       13
#define KOLEOS_PIN_LCD_PCLK     38
#define KOLEOS_PIN_LCD_RST      39

#define KOLEOS_PIN_I2C_SCL      14
#define KOLEOS_PIN_I2C_SDA      15
#define KOLEOS_PIN_TP_INT       11
#define KOLEOS_PIN_TP_RST       40

#define KOLEOS_PIN_TWAI_TX      17
#define KOLEOS_PIN_TWAI_RX      18

/* Expansion header H2 free pins for ML307C-GC-CN OpenCPU (UART1 + optional PWRKEY). */
#define KOLEOS_PIN_LTE_TX       43
#define KOLEOS_PIN_LTE_RX       44
#define KOLEOS_PIN_LTE_PWRKEY   16

#define KOLEOS_PIN_I2S_DOUT     8
#define KOLEOS_PIN_I2S_BCLK     9
#define KOLEOS_PIN_I2S_DIN      10
#define KOLEOS_PIN_I2S_MCLK     42
#define KOLEOS_PIN_I2S_WS       45
#define KOLEOS_PIN_PA_CTRL      46
#define KOLEOS_PIN_IMU_INT2     21

#define KOLEOS_I2C_ADDR_ES8311  0x18
#define KOLEOS_I2C_ADDR_TCA9554 0x20
#define KOLEOS_I2C_ADDR_AXP2101 0x34
#define KOLEOS_I2C_ADDR_ES7210  0x40
#define KOLEOS_I2C_ADDR_PCF85063 0x51
#define KOLEOS_I2C_ADDR_CST9217 0x5A
#define KOLEOS_I2C_ADDR_QMI8658 0x6B

typedef struct {
    float roll_deg;
    float pitch_deg;
    bool valid;
} koleos_attitude_t;

bool koleos_board_init(void);
bool koleos_board_display_ready(void);
void koleos_board_set_brightness(uint8_t percent);
uint8_t koleos_board_brightness(void);
bool koleos_board_read_attitude(koleos_attitude_t *out);
void koleos_board_chime(void);
void koleos_board_play_boot_chime(void);
void koleos_board_play_shutdown_chime(void);
void koleos_board_play_shift_beep(void);
void koleos_board_play_tl_tick(bool final_sec);
void koleos_board_play_tl_go(void);
void koleos_board_pmu_prepare_sleep(void);
bool koleos_board_sample_battery(void);
void koleos_board_copy_battery(axp2101_battery_t *out);
axp2101_power_policy_t koleos_board_apply_power_policy(bool engine_off);
axp2101_power_policy_t koleos_board_power_policy(void);
int koleos_board_hour_local(void); /* 0-23, or -1 if RTC unavailable */
uint32_t koleos_board_date_ymd(void); /* YYYYMMDD, or 0 if RTC date unavailable */
bool koleos_board_set_datetime(int year, int month, int day, int hour, int min, int sec, int dotw);
bool koleos_board_get_datetime_str(char *buf, size_t buf_len);
bool koleos_board_get_time_str(char *buf, size_t buf_len);
uint32_t koleos_board_rtc_sync_seq(void);
typedef struct {
    koleos_kba_header_t header;
    uint8_t *frames; /* PSRAM-allocated RGB565 frames; NULL if absent */
} koleos_boot_anim_t;

bool koleos_board_load_boot_anim(koleos_boot_anim_t *out);
void koleos_board_free_boot_anim(koleos_boot_anim_t *anim);
bool koleos_board_sd_detected(void);
bool koleos_board_load_sd_stats(koleos_stats_t *stats, bool *out_needs_sd_sync);
bool koleos_board_save_sd_stats(const koleos_stats_t *stats, uint32_t reset_ymd, bool has_reset);

#define KOLEOS_SD_NAME_MAX 64

typedef struct {
    char name[KOLEOS_SD_NAME_MAX + 1];
    uint32_t size;
} koleos_sd_file_info_t;

typedef enum {
    KOLEOS_SD_OK = 0,
    KOLEOS_SD_ERR_BUSY,
    KOLEOS_SD_ERR_NO_CARD,
    KOLEOS_SD_ERR_NOT_FOUND,
    KOLEOS_SD_ERR_BAD_NAME,
    KOLEOS_SD_ERR_IO,
} koleos_sd_status_t;

koleos_sd_status_t koleos_board_list_sd_files(koleos_sd_file_info_t *out, size_t max_count,
                                              size_t *out_count);
koleos_sd_status_t koleos_board_stream_sd_file(const char *name,
                                               bool (*begin_cb)(uint32_t file_size, void *ctx),
                                               bool (*send_cb)(const uint8_t *buf, size_t len, void *ctx),
                                               void *ctx);
koleos_sd_status_t koleos_board_delete_sd_file(const char *name);
/* Temporary SWC CAN capture helpers: hold s_sd_mux while the CSV stays open. */
bool koleos_board_open_can_log(FILE **out_f, char *out_name, size_t out_name_len);
void koleos_board_close_can_log(FILE *f);

bool koleos_board_lock(void);
void koleos_board_unlock(void);

#ifdef __cplusplus
}
#endif
