#pragma once

#include "koleos_can.h"
#include "koleos_fsm.h"
#include "koleos_ota.h"
#include "koleos_stats.h"
#include "koleos_traffic_logic.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void koleos_ui_init(void);
bool koleos_ui_boot_done(void);
bool koleos_ui_input_busy(void);
bool koleos_ui_take_stats_reset(void);
void koleos_ui_tick(const koleos_snapshot_t *snap, const koleos_fsm_t *fsm,
                    const koleos_ota_snapshot_t *ota, const koleos_stats_t *stats,
                    const koleos_tl_view_t *tl,
                    float roll_deg, float pitch_deg,
                    bool imu_valid, int hour_local, const char *rtc_time_str);

#ifdef __cplusplus
}
#endif
