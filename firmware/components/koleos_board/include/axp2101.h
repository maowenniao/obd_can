#pragma once

#include "axp2101_decode.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AXP2101_I2C_ADDR 0x34
#define AXP2101_CHIP_ID  0x4A

typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    bool ready;
    bool chg_enabled;
    bool chg_state_known;
} axp2101_t;

esp_err_t axp2101_init(axp2101_t *pmu, i2c_master_bus_handle_t bus);
esp_err_t axp2101_read_battery_mv(axp2101_t *pmu, uint16_t *mv);
esp_err_t axp2101_read_battery(axp2101_t *pmu, axp2101_battery_t *out);
esp_err_t axp2101_set_charging_enabled(axp2101_t *pmu, bool enable);
esp_err_t axp2101_prepare_sleep(axp2101_t *pmu);

#ifdef __cplusplus
}
#endif
