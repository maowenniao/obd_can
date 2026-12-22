#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* AXP2101 STATUS1 (0x00) */
#define AXP2101_STATUS1_BAT_PRESENT 0x08u
#define AXP2101_STATUS1_VBUS_GOOD   0x20u

/* AXP2101 STATUS2 (0x01) bits 6:5 battery current direction */
#define AXP2101_CHG_STANDBY     0x00u /* standby / charge complete */
#define AXP2101_CHG_CHARGING    0x01u
#define AXP2101_CHG_DISCHARGING 0x02u

#define AXP2101_REG_STATUS1     0x00u
#define AXP2101_REG_STATUS2     0x01u
#define AXP2101_REG_GAUGE_CTRL  0x18u
#define AXP2101_GAUGE_ENABLE    0x08u
#define AXP2101_REG_BAT_DET     0x68u
#define AXP2101_BAT_DET_ENABLE  0x01u
#define AXP2101_REG_BATT_PERCENT 0xA4u

typedef enum {
    AXP2101_LEVEL_UNKNOWN = 0,
    AXP2101_LEVEL_LOW,      /* < 20% */
    AXP2101_LEVEL_MID,      /* 20–35% */
    AXP2101_LEVEL_HIGH,     /* >= 35% */
    AXP2101_LEVEL_CHARGING
} axp2101_level_t;

typedef struct {
    bool valid;
    bool bat_present;
    bool vbus_good;
    uint8_t chg_status;
    uint8_t percent;
} axp2101_battery_t;

void axp2101_battery_clear(axp2101_battery_t *out);

/* Decode STATUS1 / STATUS2 / BATT_PERCENT. Percent > 100 or a missing
 * battery marks valid=false so the UI can show --% instead of 0%. */
void axp2101_decode_battery(uint8_t status1, uint8_t status2, uint8_t batt_percent,
                            bool i2c_ok, axp2101_battery_t *out);

bool axp2101_is_charging(const axp2101_battery_t *batt);
axp2101_level_t axp2101_display_level(const axp2101_battery_t *batt);

/* Footer token: "85%", "85%+", or "--%". */
void axp2101_format_footer_pct(const axp2101_battery_t *batt, char *buf, size_t buf_len);

/* P1 footer: "14.0V | 48210 km | 85%" (or "--%" / "85%+"). */
void axp2101_format_p1_footer(bool volt_valid, float volt_v, bool odo_valid, uint32_t odo_km,
                              const axp2101_battery_t *batt, char *buf, size_t buf_len);

/* P3 onboard line: "DEV 85%", "DEV 85% CHG", or "DEV --%". */
void axp2101_format_p3_dev(const axp2101_battery_t *batt, char *buf, size_t buf_len);

#ifdef __cplusplus
}
#endif
