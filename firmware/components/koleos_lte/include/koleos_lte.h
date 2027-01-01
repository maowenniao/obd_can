#pragma once

#include "koleos_can.h"
#include "koleos_lte_logic.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool ready;
    koleos_lte_gps_t gps;
    koleos_lte_status_t lte;
    uint32_t tx_tel_count;
    uint32_t tx_evt_count;
    uint32_t rx_line_count;
} koleos_lte_snapshot_t;

bool koleos_lte_init(void);
void koleos_lte_stop(void);

/* Called from ui_task loop. Respects input_busy before touching PCF85063 RTC I2C.
 * dev_bat_pct: 0..100, or -1 if onboard Li-Po is unavailable. */
void koleos_lte_tick(uint32_t now_ms, const koleos_snapshot_t *snap,
                     bool engine_running, int dev_bat_pct,
                     uint32_t rtc_date_ymd, bool input_busy);

/* Sends trip_end event + {"t":"pwr","mode":"park"} and waits for UART TX drain
 * before ESP32-S3 enters deep sleep. */
void koleos_lte_send_trip_end_and_park(const vehicle_telemetry_t *t);

void koleos_lte_get_snapshot(koleos_lte_snapshot_t *out);

#ifdef __cplusplus
}
#endif
