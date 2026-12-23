#include "axp2101.h"

#include "esp_log.h"

static const char *TAG = "axp2101";

enum {
    AXP2101_REG_CHIP_ID = 0x03,
    AXP2101_REG_ADC_CTRL = 0x30,
    AXP2101_REG_VBAT_H = 0x34,
    AXP2101_REG_VBAT_L = 0x35,
};

static esp_err_t write_reg(axp2101_t *pmu, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(pmu->dev, buf, sizeof(buf), 100);
}

static esp_err_t read_reg(axp2101_t *pmu, uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(pmu->dev, &reg, 1, val, 1, 100);
}

static esp_err_t set_reg_bits(axp2101_t *pmu, uint8_t reg, uint8_t bits)
{
    uint8_t val = 0;
    esp_err_t err = read_reg(pmu, reg, &val);
    if (err != ESP_OK) {
        return err;
    }
    if ((val & bits) == bits) {
        return ESP_OK;
    }
    return write_reg(pmu, reg, (uint8_t)(val | bits));
}

static esp_err_t clear_reg_bits(axp2101_t *pmu, uint8_t reg, uint8_t bits)
{
    uint8_t val = 0;
    esp_err_t err = read_reg(pmu, reg, &val);
    if (err != ESP_OK) {
        return err;
    }
    if ((val & bits) == 0) {
        return ESP_OK;
    }
    return write_reg(pmu, reg, (uint8_t)(val & (uint8_t)(~bits)));
}

esp_err_t axp2101_init(axp2101_t *pmu, i2c_master_bus_handle_t bus)
{
    if (pmu == NULL || bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    pmu->bus = bus;
    pmu->ready = false;
    pmu->chg_enabled = true;
    pmu->chg_state_known = false;

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &pmu->dev);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t id = 0;
    err = read_reg(pmu, AXP2101_REG_CHIP_ID, &id);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AXP2101 not responding on I2C 0x%02X", AXP2101_I2C_ADDR);
        (void)i2c_master_bus_rm_device(pmu->dev);
        pmu->dev = NULL;
        return err;
    }
    if (id != AXP2101_CHIP_ID) {
        ESP_LOGE(TAG, "Unexpected AXP2101 chip id 0x%02X", id);
        (void)i2c_master_bus_rm_device(pmu->dev);
        pmu->dev = NULL;
        return ESP_ERR_NOT_FOUND;
    }

    /* Enable VBAT / VBUS / VSYS ADC channels used for board telemetry.
     * Leave DCDC/LDO rail voltages untouched. */
    uint8_t adc = 0;
    err = read_reg(pmu, AXP2101_REG_ADC_CTRL, &adc);
    if (err != ESP_OK) {
        (void)i2c_master_bus_rm_device(pmu->dev);
        pmu->dev = NULL;
        return err;
    }
    adc |= 0x0D; /* VBAT, VBUS, VSYS */
    err = write_reg(pmu, AXP2101_REG_ADC_CTRL, adc);
    if (err != ESP_OK) {
        (void)i2c_master_bus_rm_device(pmu->dev);
        pmu->dev = NULL;
        return err;
    }

    /* Fuel gauge and battery detect default on; re-enable only those bits
     * so a previous firmware cannot leave percentage stuck at 0. */
    err = set_reg_bits(pmu, AXP2101_REG_GAUGE_CTRL, AXP2101_GAUGE_ENABLE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 fuel gauge enable failed");
    }
    err = set_reg_bits(pmu, AXP2101_REG_BAT_DET, AXP2101_BAT_DET_ENABLE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 battery detect enable failed");
    }

    /* AXP2101 preserves register state across ESP32 deep sleep. Always restore
     * main cell charging on boot so a prior battery-first shutdown cannot leave
     * charging stuck disabled while driving. */
    err = set_reg_bits(pmu, AXP2101_REG_GAUGE_CTRL, AXP2101_CELL_BAT_CHG_EN);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 cell charger re-enable failed");
    } else {
        pmu->chg_enabled = true;
        pmu->chg_state_known = true;
    }

    pmu->ready = true;
    axp2101_battery_t batt;
    if (axp2101_read_battery(pmu, &batt) == ESP_OK && batt.valid) {
        ESP_LOGI(TAG, "AXP2101 ready, battery %u%%%s", (unsigned)batt.percent,
                 axp2101_is_charging(&batt) ? " charging" : "");
    } else {
        uint16_t mv = 0;
        if (axp2101_read_battery_mv(pmu, &mv) == ESP_OK) {
            ESP_LOGI(TAG, "AXP2101 ready, battery %u mV", mv);
        } else {
            ESP_LOGI(TAG, "AXP2101 ready");
        }
    }
    return ESP_OK;
}

esp_err_t axp2101_read_battery_mv(axp2101_t *pmu, uint16_t *mv)
{
    if (pmu == NULL || mv == NULL || !pmu->ready) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t hi = 0;
    uint8_t lo = 0;
    esp_err_t err = read_reg(pmu, AXP2101_REG_VBAT_H, &hi);
    if (err != ESP_OK) {
        return err;
    }
    err = read_reg(pmu, AXP2101_REG_VBAT_L, &lo);
    if (err != ESP_OK) {
        return err;
    }
    *mv = (uint16_t)(((hi & 0x1F) << 8) | lo);
    return ESP_OK;
}

esp_err_t axp2101_read_battery(axp2101_t *pmu, axp2101_battery_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    axp2101_battery_clear(out);
    if (pmu == NULL || !pmu->ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t status1 = 0;
    uint8_t status2 = 0;
    uint8_t percent = 0;
    esp_err_t err = read_reg(pmu, AXP2101_REG_STATUS1, &status1);
    if (err != ESP_OK) {
        return err;
    }
    err = read_reg(pmu, AXP2101_REG_STATUS2, &status2);
    if (err != ESP_OK) {
        return err;
    }
    err = read_reg(pmu, AXP2101_REG_BATT_PERCENT, &percent);
    if (err != ESP_OK) {
        return err;
    }
    axp2101_decode_battery(status1, status2, percent, true, out);
    return ESP_OK;
}

esp_err_t axp2101_set_charging_enabled(axp2101_t *pmu, bool enable)
{
    if (pmu == NULL || !pmu->ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (pmu->chg_state_known && pmu->chg_enabled == enable) {
        return ESP_OK;
    }
    /* Read-modify-write only bit 1 (CELL_BAT_CHG_EN); keep GAUGE_ENABLE (bit 3)
     * and backup/button battery charge (bit 2) untouched. */
    esp_err_t err = enable ? set_reg_bits(pmu, AXP2101_REG_GAUGE_CTRL, AXP2101_CELL_BAT_CHG_EN)
                           : clear_reg_bits(pmu, AXP2101_REG_GAUGE_CTRL, AXP2101_CELL_BAT_CHG_EN);
    if (err == ESP_OK) {
        pmu->chg_enabled = enable;
        pmu->chg_state_known = true;
        ESP_LOGI(TAG, "AXP2101 main cell charging %s", enable ? "ENABLED" : "PAUSED (battery-first)");
    } else {
        ESP_LOGW(TAG, "AXP2101 set charging=%d failed (%s)", enable ? 1 : 0, esp_err_to_name(err));
    }
    return err;
}

esp_err_t axp2101_prepare_sleep(axp2101_t *pmu)
{
    if (pmu == NULL || !pmu->ready) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Keep the existing power rails; the gauge wakes from TWAI, not PMU IRQ. */
    uint8_t status = 0;
    uint8_t gctrl = 0;
    (void)read_reg(pmu, AXP2101_REG_STATUS1, &status);
    (void)read_reg(pmu, AXP2101_REG_GAUGE_CTRL, &gctrl);
    ESP_LOGI(TAG, "AXP2101 sleep prepare, status1=0x%02X reg18=0x%02X chg_en=%d",
             status, gctrl, (gctrl & AXP2101_CELL_BAT_CHG_EN) ? 1 : 0);
    return ESP_OK;
}
