#include "axp2101_decode.h"

#include <stdio.h>
#include <string.h>

void axp2101_battery_clear(axp2101_battery_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
}

void axp2101_decode_battery(uint8_t status1, uint8_t status2, uint8_t batt_percent,
                            bool i2c_ok, axp2101_battery_t *out)
{
    if (out == NULL) {
        return;
    }
    axp2101_battery_clear(out);
    if (!i2c_ok) {
        return;
    }

    out->bat_present = (status1 & AXP2101_STATUS1_BAT_PRESENT) != 0;
    out->vbus_good = (status1 & AXP2101_STATUS1_VBUS_GOOD) != 0;
    out->chg_status = (uint8_t)((status2 >> 5) & 0x03u);
    out->percent = batt_percent;

    if (!out->bat_present) {
        return;
    }
    if (batt_percent > 100u) {
        out->percent = 0;
        return;
    }
    out->valid = true;
}

bool axp2101_is_charging(const axp2101_battery_t *batt)
{
    return batt != NULL && batt->valid && batt->chg_status == AXP2101_CHG_CHARGING;
}

axp2101_level_t axp2101_display_level(const axp2101_battery_t *batt)
{
    if (batt == NULL || !batt->valid) {
        return AXP2101_LEVEL_UNKNOWN;
    }
    if (axp2101_is_charging(batt)) {
        return AXP2101_LEVEL_CHARGING;
    }
    if (batt->percent < 20u) {
        return AXP2101_LEVEL_LOW;
    }
    if (batt->percent < 35u) {
        return AXP2101_LEVEL_MID;
    }
    return AXP2101_LEVEL_HIGH;
}

axp2101_power_policy_t axp2101_choose_power_policy(const axp2101_battery_t *batt,
                                                   bool engine_off,
                                                   axp2101_power_policy_t prev_policy)
{
    if (!engine_off) {
        return AXP2101_PWR_ALLOW_CHARGE;
    }
    if (batt == NULL || !batt->valid || !batt->bat_present) {
        return AXP2101_PWR_FALLBACK_NO_BAT;
    }
    if (batt->percent < AXP2101_PREFER_BAT_MIN_PCT) {
        return AXP2101_PWR_FALLBACK_LOW_BAT;
    }
    if (prev_policy == AXP2101_PWR_FALLBACK_LOW_BAT &&
        batt->percent <= AXP2101_CHG_STOP_PCT) {
        return AXP2101_PWR_FALLBACK_LOW_BAT;
    }
    return AXP2101_PWR_PREFER_BATTERY;
}

bool axp2101_policy_allows_charging(axp2101_power_policy_t policy)
{
    return policy != AXP2101_PWR_PREFER_BATTERY;
}

const char *axp2101_power_policy_label(axp2101_power_policy_t policy)
{
    switch (policy) {
    case AXP2101_PWR_PREFER_BATTERY:
        return "BAT-FIRST (CHG PAUSED)";
    case AXP2101_PWR_FALLBACK_NO_BAT:
        return "FALLBACK: NO BATTERY";
    case AXP2101_PWR_FALLBACK_LOW_BAT:
        return "CHG: LOW BAT (<20% -> >50%)";
    case AXP2101_PWR_ALLOW_CHARGE:
    default:
        return "OBD CHG ALLOWED";
    }
}

void axp2101_format_footer_pct(const axp2101_battery_t *batt, char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len == 0) {
        return;
    }
    if (batt == NULL || !batt->valid) {
        snprintf(buf, buf_len, "--%%");
        return;
    }
    if (axp2101_is_charging(batt)) {
        snprintf(buf, buf_len, "%u%%+", (unsigned)batt->percent);
        return;
    }
    snprintf(buf, buf_len, "%u%%", (unsigned)batt->percent);
}

void axp2101_format_p1_footer(bool volt_valid, float volt_v, bool odo_valid, uint32_t odo_km,
                              const axp2101_battery_t *batt, char *buf, size_t buf_len)
{
    char pct[8];
    if (buf == NULL || buf_len == 0) {
        return;
    }
    axp2101_format_footer_pct(batt, pct, sizeof(pct));
    if (volt_valid && odo_valid) {
        snprintf(buf, buf_len, "%.1fV | %u km | %s", volt_v, (unsigned)odo_km, pct);
    } else if (volt_valid) {
        snprintf(buf, buf_len, "%.1fV | -- km | %s", volt_v, pct);
    } else if (odo_valid) {
        snprintf(buf, buf_len, "--.-V | %u km | %s", (unsigned)odo_km, pct);
    } else {
        snprintf(buf, buf_len, "--.-V | -- km | %s", pct);
    }
}

void axp2101_format_p3_dev(const axp2101_battery_t *batt, char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len == 0) {
        return;
    }
    if (batt == NULL || !batt->valid) {
        snprintf(buf, buf_len, "DEV --%%");
        return;
    }
    if (axp2101_is_charging(batt)) {
        snprintf(buf, buf_len, "DEV %u%% CHG", (unsigned)batt->percent);
        return;
    }
    snprintf(buf, buf_len, "DEV %u%%", (unsigned)batt->percent);
}
