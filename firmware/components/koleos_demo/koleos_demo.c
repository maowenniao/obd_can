#include "koleos_demo.h"
#include "koleos_imu_math.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

static koleos_imu_filter_t s_demo_g;
static bool s_demo_g_ready;
static _Atomic bool s_demo_peak_req;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void koleos_demo_reset_peaks(void)
{
    atomic_store(&s_demo_peak_req, true);
}

void koleos_demo_fill(vehicle_telemetry_t *t, uint32_t now_ms)
{
    float sec = (float)now_ms / 1000.0f;
    float wave = sinf(sec * 0.7f);
    float wave2 = sinf(sec * 0.35f + 1.2f);

    vehicle_telemetry_note_rx(t, (uint64_t)now_ms * 1000ull);

    t->rpm.valid = true;
    t->rpm.value = 900.0f + (wave + 1.0f) * 1600.0f;
    t->accel_pct.valid = true;
    t->accel_pct.value = 12.0f + (wave + 1.0f) * 18.0f;
    t->torque_nm.valid = true;
    t->torque_nm.value = 40.0f + wave * 50.0f;
    t->speed_kmh.valid = true;
    t->speed_kmh.value = 48.0f + wave2 * 22.0f;
    t->wheel_fl_rpm.valid = true;
    t->wheel_fr_rpm.valid = true;
    t->wheel_rl_rpm.valid = true;
    t->wheel_rr_rpm.valid = true;
    t->wheel_fl_rpm.value = t->speed_kmh.value * 8.0f;
    t->wheel_fr_rpm.value = t->speed_kmh.value * 8.0f;
    t->wheel_rl_rpm.value = t->speed_kmh.value * 8.0f;
    t->wheel_rr_rpm.value = t->speed_kmh.value * 8.0f;
    t->steer_deg.valid = true;
    t->steer_deg.value = wave2 * 35.0f;
    t->steer_rate_dps.valid = true;
    t->steer_rate_dps.value = cosf(sec * 0.35f + 1.2f) * 12.0f;
    t->gear_valid = true;
    t->gear = KOLEOS_GEAR_D;
    t->coolant_c.valid = true;
    t->coolant_c.value = 88.0f + wave * 4.0f;
    t->fuel_inj_mm3.valid = true;
    t->fuel_inj_mm3.value = 20.0f + (wave + 1.0f) * 8.0f;
    t->fuel_rate_lph.valid = false;
    t->odometer_km.valid = true;
    t->odometer_km.value = 48210u;
    t->fuel_raw_l.valid = true;
    t->fuel_raw_l.value = 38.0f + wave * 0.4f;

    for (int i = 0; i < KOLEOS_TIRE_COUNT; ++i) {
        t->tire[i].online = true;
        t->tire[i].pressure_valid = true;
        t->tire[i].temp_valid = true;
        t->tire[i].pressure_raw = 168;
        t->tire[i].pressure_bar = 2.30f + 0.02f * (float)i;
        t->tire[i].temp_c = 28.0f + (float)i;
    }
    /* Exercise the offline TPMS path on the rear-left sensor. */
    if (((now_ms / 8000u) % 2u) == 1u) {
        t->tire[KOLEOS_TIRE_RL].online = false;
        t->tire[KOLEOS_TIRE_RL].pressure_valid = false;
        t->tire[KOLEOS_TIRE_RL].pressure_raw = KOLEOS_TPMS_OFFLINE_RAW;
        t->tire[KOLEOS_TIRE_RL].temp_valid = false;
    }

    t->battery_soc_pct.valid = true;
    t->battery_soc_pct.value = 82.0f;
    t->module_voltage_v.valid = true;
    t->module_voltage_v.value = 14.1f + wave * 0.15f;
    t->cvt_oil_c.valid = true;
    /* Periodically cross the CVT warning threshold so the P1 badge can be tapped. */
    t->cvt_oil_c.value = (((now_ms / 10000u) % 2u) == 1u) ? 124.0f : 86.0f;

    /* Cycle all 5 Multi-Sense drive modes, skins, ambient colors, day/night, and dimmer every 10 s. */
    {
        static const struct {
            koleos_drive_mode_t mode;
            koleos_cluster_skin_t skin;
            uint8_t ambi;
            bool night;
            float dimmer;
        } k_demo_themes[5] = {
            {KOLEOS_DRIVE_MODE_ECO,     KOLEOS_SKIN_ECO,     1u, false, 80.0f}, /* ECO: S1 + Green */
            {KOLEOS_DRIVE_MODE_COMFORT, KOLEOS_SKIN_COMFORT, 3u, false, 85.0f}, /* COMFORT: S2 + Blue */
            {KOLEOS_DRIVE_MODE_NEUTRAL, KOLEOS_SKIN_NORMAL,  5u, false, 80.0f}, /* NEUTRAL: S3 + Gold */
            {KOLEOS_DRIVE_MODE_SPORT,   KOLEOS_SKIN_DYNAMIC, 2u, true,  90.0f}, /* SPORT: S4 + Red */
            {KOLEOS_DRIVE_MODE_PERSO,   KOLEOS_SKIN_NORMAL,  4u, true,  65.0f}, /* PERSO: S3 + Purple */
        };
        uint32_t phase = (now_ms / 10000u) % 5u;
        t->drive_mode_valid = true;
        t->drive_mode = k_demo_themes[phase].mode;
        t->cluster_skin_valid = true;
        t->cluster_skin = k_demo_themes[phase].skin;
        t->ambi_color_valid = (k_demo_themes[phase].ambi != 0u);
        t->ambi_color = k_demo_themes[phase].ambi;
        t->ambi_intensity_pct.valid = true;
        t->ambi_intensity_pct.value = 80.0f;
        t->day_night_valid = true;
        t->is_night = k_demo_themes[phase].night;
        t->dimmer_pct.valid = true;
        t->dimmer_pct.value = k_demo_themes[phase].dimmer;
    }

    /* Demo telltale warnings on P1 (brake follows deceleration slope). */
    t->brake_valid = true;
    t->brake_pressed = (cosf(sec * 0.35f + 1.2f) < -0.35f);
    t->seatbelt_valid = true;
    t->seatbelt_unfastened = (((now_ms / 4000u) % 4u) == 1u);
    t->epb_valid = true;
    t->epb_applied = (((now_ms / 4000u) % 4u) == 2u);
    t->turn_left_valid = true;
    t->turn_left_on = (((now_ms / 4000u) % 4u) == 0u);
    t->turn_right_valid = true;
    t->turn_right_on = (((now_ms / 4000u) % 4u) == 2u);

    /* Mutually exclusive Cruise (0x58) / Speed Limiter (0x28) / OFF (0x08),
     * plus Auto Start-Stop enabled (0x00) / disabled (0x80). */
    {
        uint32_t cruise_phase = (now_ms / 6000u) % 3u;
        t->cruise_valid = true;
        t->cruise_mode = (cruise_phase == 0u) ? KOLEOS_CRUISE_ON
                       : (cruise_phase == 1u) ? KOLEOS_CRUISE_LIMITER
                                              : KOLEOS_CRUISE_OFF;
    }
    t->start_stop_valid = true;
    t->start_stop_off = (((now_ms / 5000u) % 2u) == 1u);

    if (!s_demo_g_ready) {
        koleos_imu_filter_init(&s_demo_g);
        s_demo_g_ready = true;
    }
    if (atomic_exchange(&s_demo_peak_req, false)) {
        koleos_imu_filter_reset_peaks(&s_demo_g);
    }
    float lat = 0.0f;
    float lon = 0.0f;
    koleos_imu_demo_g(now_ms, &lat, &lon);
    koleos_imu_filter_push_vehicle(&s_demo_g, lat, lon);
    t->lat_g = s_demo_g.lat_g;
    t->lon_g = s_demo_g.lon_g;
    t->total_g = s_demo_g.total_g;
    t->peak_lat_g = s_demo_g.peak_lat_g;
    t->peak_lon_g = s_demo_g.peak_lon_g;
    t->peak_total_g = s_demo_g.peak_total_g;
    t->imu_valid = true;

    vehicle_telemetry_update_trip_max(t);
}
