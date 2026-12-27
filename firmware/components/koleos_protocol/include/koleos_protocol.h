#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_CAN_BITRATE_KBPS 500
#define KOLEOS_CAN_MAX_DLC      8u

/* Passive IDs from 15_40__CAN_V_M5H_v6.0 (xZJ). */
#define KOLEOS_ID_ENGINE          0x15Cu
#define KOLEOS_ID_PT_SETPOINT     0x15Au
#define KOLEOS_ID_STEERING        0x0E1u
#define KOLEOS_ID_WHEEL_FRONT     0x29Au
#define KOLEOS_ID_WHEEL_REAR      0x1DEu
#define KOLEOS_ID_GEAR_LEVER      0x18Du
#define KOLEOS_ID_RANGE           0x194u
#define KOLEOS_ID_GEAR_DISPLAY    0x41Fu
#define KOLEOS_ID_COOLANT         0x411u
#define KOLEOS_ID_FUEL_INJ        0x412u
#define KOLEOS_ID_ODOMETER        0x36Fu
#define KOLEOS_ID_FUEL            0x44Eu
#define KOLEOS_ID_TPMS            0x549u
#define KOLEOS_ID_SOC             0x224u
#define KOLEOS_ID_BATT_VOLT       0x450u
#define KOLEOS_ID_CVT_OIL         0x3A8u
#define KOLEOS_ID_CLUSTER_R4      0x2BEu
#define KOLEOS_ID_LIGHT_STATUS    0x453u
#define KOLEOS_ID_BRAKE_STATUS    0x454u
#define KOLEOS_ID_TURN_FLASH      0x458u
#define KOLEOS_ID_BCM_STATUS_R1   0x459u
#define KOLEOS_ID_USER_PREF_R2    0x503u
#define KOLEOS_ID_MM_MMI_R1       0x529u
#define KOLEOS_ID_DISTANCE_TOTAL  0x573u
#define KOLEOS_ID_DRIVE_MODE      0x45Au
#define KOLEOS_ID_START_STOP      0x460u
#define KOLEOS_ID_SEATBELT        0x583u
#define KOLEOS_ID_EPB             0x5D9u

#define KOLEOS_UDS_ECM_REQ       0x7E0u
#define KOLEOS_UDS_ECM_RSP       0x7E8u
#define KOLEOS_UDS_TCM_REQ       0x7E1u
#define KOLEOS_UDS_TCM_RSP       0x7E9u
#define KOLEOS_UDS_BCM_REQ       0x745u
#define KOLEOS_UDS_BCM_RSP       0x765u
#define KOLEOS_UDS_USM_REQ       0x74Du
#define KOLEOS_UDS_USM_RSP       0x76Du
#define KOLEOS_UDS_CLUSTER_REQ   0x743u
#define KOLEOS_UDS_CLUSTER_RSP   0x763u

#define KOLEOS_UDS_SID_READ      0x22u
#define KOLEOS_UDS_SID_POS       0x62u
#define KOLEOS_UDS_SID_NEG       0x7Fu

#define KOLEOS_DID_TCM_CVT_OIL     0x110Cu
#define KOLEOS_DID_TCM_GEAR        0x1119u
#define KOLEOS_DID_BCM_PRESS_0     0x800Au
#define KOLEOS_DID_BCM_PRESS_1     0x8012u
#define KOLEOS_DID_BCM_PRESS_2     0x8019u
#define KOLEOS_DID_BCM_PRESS_3     0x8020u
#define KOLEOS_DID_BCM_TEMP_0      0x800Bu
#define KOLEOS_DID_BCM_TEMP_1      0x8013u
#define KOLEOS_DID_BCM_TEMP_2      0x801Au
#define KOLEOS_DID_BCM_TEMP_3      0x8021u
#define KOLEOS_DID_BCM_TPMS_STATE  0x40EEu
#define KOLEOS_DID_BCM_TPMS_POS    0x4102u
#define KOLEOS_DID_USM_SOC         0x6037u
#define KOLEOS_DID_USM_VOLT        0x6005u
#define KOLEOS_DID_ECM_RPM         0x1201u
#define KOLEOS_DID_ECM_COOLANT     0x1101u
#define KOLEOS_DID_ECM_VOLT        0x1103u
#define KOLEOS_DID_ECM_PEDAL       0x117Cu
#define KOLEOS_DID_ECM_TORQUE      0x2004u
#define KOLEOS_DID_ECM_SOC         0x2958u
#define KOLEOS_DID_ECM_SPEED       0x121Au
#define KOLEOS_DID_CLUSTER_ODO     0x0207u

#define KOLEOS_TPMS_OFFLINE_RAW       0xFFu
#define KOLEOS_TPMS_UDS_PRESS_INVALID 0x03FFu
#define KOLEOS_TPMS_UDS_TEMP_INVALID  0x7Fu
#define KOLEOS_STEER_INVALID_RAW      0xFFFFu
#define KOLEOS_DISTANCE_TOTAL_INVALID 0x0FFFFFFFu
#define KOLEOS_TIRE_FL 0
#define KOLEOS_TIRE_FR 1
#define KOLEOS_TIRE_RR 2
#define KOLEOS_TIRE_RL 3
#define KOLEOS_TIRE_COUNT 4
#define KOLEOS_TPMS_SLOT_COUNT 4

/* Passive sample stays preferred over UDS fallback for this long. */
#define KOLEOS_PASSIVE_HOLD_US 1000000ull
/* 0x412 B0 is a modulo-256 cumulative fuel injection counter (80 mm3/LSB).
 * 80 mm3/s * 3600 s/h / 1,000,000 mm3/L = 0.288 L/h per LSB/s. */
#define KOLEOS_FUEL_INJ_WINDOW_US  1000000ull
#define KOLEOS_FUEL_INJ_GAP_US     5000000ull
#define KOLEOS_FUEL_INJ_LSB_TO_LPH 0.288f

/* Steering-wheel cruise/limiter +/- button passive CAN mapping (read-only).
 * Real-car SWC003.CSV verified:
 *   0x412 B3 = 0x08 OFF, 0x28 Limiter standby, 0x18 Limiter active, 0x58 Cruise standby.
 *   0x412 B2 = Set speed in km/h (0xFE/0xFF = none); + steps up (e.g. 1E->20->22),
 *              - steps down (e.g. 22->20->1E).
 * Optional raw bit-mask fallback stays disabled unless KOLEOS_SWC_CAN_ID != 0x000u. */
#ifndef KOLEOS_SWC_CAN_ID
#define KOLEOS_SWC_CAN_ID      0x000u
#endif
#ifndef KOLEOS_SWC_BYTE
#define KOLEOS_SWC_BYTE        0u
#endif
#ifndef KOLEOS_SWC_PLUS_MASK
#define KOLEOS_SWC_PLUS_MASK   0x00u
#endif
#ifndef KOLEOS_SWC_MINUS_MASK
#define KOLEOS_SWC_MINUS_MASK  0x00u
#endif
#define KOLEOS_SWC_DEBOUNCE_MS 100u
#define KOLEOS_SWC_LONG_MS     500u

typedef enum {
    KOLEOS_GEAR_P = 0,
    KOLEOS_GEAR_R = 1,
    KOLEOS_GEAR_N = 2,
    KOLEOS_GEAR_D = 3,
    KOLEOS_GEAR_M = 4,
    KOLEOS_GEAR_S = 5,
    KOLEOS_GEAR_L = 6,
    KOLEOS_GEAR_M1 = 16,
    KOLEOS_GEAR_M2 = 17,
    KOLEOS_GEAR_M3 = 18,
    KOLEOS_GEAR_M4 = 19,
    KOLEOS_GEAR_M5 = 20,
    KOLEOS_GEAR_M6 = 21,
    KOLEOS_GEAR_M7 = 22,
    KOLEOS_GEAR_M8 = 23,
    KOLEOS_GEAR_UNKNOWN = 0xFF
} koleos_gear_t;

typedef enum {
    KOLEOS_SKIN_ECO = 0,
    KOLEOS_SKIN_COMFORT = 1,
    KOLEOS_SKIN_NORMAL = 2,
    KOLEOS_SKIN_DYNAMIC = 3
} koleos_cluster_skin_t;

typedef enum {
    KOLEOS_DRIVE_MODE_UNKNOWN = 0,
    KOLEOS_DRIVE_MODE_ECO = 1,
    KOLEOS_DRIVE_MODE_COMFORT = 2,
    KOLEOS_DRIVE_MODE_NEUTRAL = 3,
    KOLEOS_DRIVE_MODE_SPORT = 4,
    KOLEOS_DRIVE_MODE_PERSO = 5
} koleos_drive_mode_t;

typedef enum {
    KOLEOS_CRUISE_OFF = 0,
    KOLEOS_CRUISE_ON = 1,
    KOLEOS_CRUISE_LIMITER = 2
} koleos_cruise_mode_t;

/* Actual Koleos II R-Link 2 instrument screen provides 5 selectable colors:
 * 1 Green, 2 Red, 3 Blue, 4 Purple, 5 Gold. Raw 0x529 values 1..15 are kept
 * intact in telemetry so on-car captures remain unambiguous. */
#define KOLEOS_AMBI_COLOR_COUNT 5u

typedef struct {
    bool valid;
    float value;
} koleos_sig_f_t;

typedef struct {
    bool valid;
    uint32_t value;
} koleos_sig_u32_t;

typedef struct {
    bool online;
    bool pressure_valid;
    bool temp_valid;
    float pressure_bar;
    float temp_c;
    uint8_t pressure_raw;
    uint8_t status;
} koleos_tire_t;

typedef struct {
    bool pressure_valid;
    bool temp_valid;
    float pressure_bar;
    float temp_c;
    uint16_t pressure_raw;
    uint8_t temp_raw;
} koleos_tpms_slot_t;

typedef struct {
    uint64_t last_rx_us;
    uint32_t frame_count;

    koleos_sig_f_t rpm;
    koleos_sig_f_t accel_pct;
    koleos_sig_f_t torque_nm;
    koleos_sig_f_t pt_setpoint_pct;
    koleos_sig_f_t wheel_fr_rpm;
    koleos_sig_f_t wheel_fl_rpm;
    koleos_sig_f_t wheel_rr_rpm;
    koleos_sig_f_t wheel_rl_rpm;
    koleos_sig_f_t speed_kmh;
    koleos_sig_f_t ref_speed_kmh;
    koleos_sig_f_t steer_deg;
    koleos_sig_f_t steer_rate_dps;
    bool gear_valid;
    koleos_gear_t gear;
    koleos_sig_f_t coolant_c;
    koleos_sig_f_t fuel_inj_mm3;
    /* Derived from 0x412 B0 rolling counter (80 mm3/LSB) over >=1 s window. */
    koleos_sig_f_t fuel_rate_lph;
    koleos_sig_u32_t odometer_km;
    koleos_sig_f_t fuel_raw_l;

    /* Cluster theme, ambient lighting, light sensor, and dimmer dial signals. */
    bool cluster_skin_valid;
    koleos_cluster_skin_t cluster_skin;
    koleos_sig_f_t dimmer_pct;
    bool ambi_color_valid;
    uint8_t ambi_color; /* 1..15 from 0x529 AmbiLightColorStatus */
    koleos_sig_f_t ambi_intensity_pct;
    bool day_night_valid;
    bool is_night;

    /* P1 telltale warning states (all verified from real-car CAN002.CSV + CAN005.CSV).
     * Brake: 0x454 B2 (0x20/0x40/0x80) + 0x194 B5 echo.
     * Seatbelt: 0x583 B1 (0x40 unfastened).
     * EPB: 0x5D9 B0 (0x10 applied) + 0x454 B7 backup (0x08/0x10).
     * Turn signals: 0x453 B1 (0x08 left, 0x10 right, solid bits; flash mirrored on 0x458 B3).
     * Hazard: 0x459 B4 (0x01 solid active). */
    bool brake_valid;
    bool brake_pressed;
    bool seatbelt_valid;
    bool seatbelt_unfastened;
    bool epb_valid;
    bool epb_applied;
    bool turn_left_valid;
    bool turn_left_on;
    bool turn_right_valid;
    bool turn_right_on;
    bool hazard_valid;
    bool hazard_on;

    /* Exterior lights (0x453 B1/B2), cruise/limiter (0x412 B3),
     * auto start-stop (0x411 B4), and 5 Multi-Sense drive modes (0x45A B2[2:0]). */
    bool lights_valid;
    bool light_pos_on;
    bool light_low_on;
    bool light_high_on;
    bool cruise_valid;
    koleos_cruise_mode_t cruise_mode;
    bool start_stop_valid;
    bool start_stop_off;
    bool drive_mode_valid;
    koleos_drive_mode_t drive_mode;

    /* Steering-wheel cruise/limiter +/-:
     * - SWC003.CSV verified 0x412 B2 set-speed delta -> swc_next_seq / swc_prev_seq
     * - Optional raw button state for bench/direct button mapping -> swc_plus/swc_minus */
    bool swc_valid;
    bool swc_plus;
    bool swc_minus;
    bool swc_set_valid;
    uint8_t swc_set_kmh;
    uint32_t swc_next_seq;
    uint32_t swc_prev_seq;

    /* SWC003.CSV + CAN005.CSV verified 0x459 B2 ECO indicator flag (0x10=ON, 0x20=OFF):
     * re-pressing physical ECO button while already in ECO emits a 1.0 s 0x10->0x20->0x10 pulse. */
    bool eco_btn_flag_valid;
    bool eco_btn_flag_on;
    uint32_t eco_btn_pulse_seq;

    koleos_tire_t tire[KOLEOS_TIRE_COUNT];
    koleos_tpms_slot_t tpms_slot[KOLEOS_TPMS_SLOT_COUNT];
    bool tpms_state_valid;
    uint8_t tpms_state[KOLEOS_TPMS_SLOT_COUNT];
    bool tpms_pos_valid;
    uint8_t tpms_pos[KOLEOS_TPMS_SLOT_COUNT];

    koleos_sig_f_t battery_soc_pct;
    koleos_sig_f_t cvt_oil_c;
    koleos_sig_f_t module_voltage_v;

    /* QMI8658 G-meter (mutex-protected with the rest of this snapshot). */
    float lat_g;
    float lon_g;
    float total_g;
    float peak_lat_g;
    float peak_lon_g;
    float peak_total_g;
    bool imu_valid;

    bool max_coolant_valid;
    float max_coolant_c;
    bool max_cvt_valid;
    float max_cvt_c;
    bool trip_voltage_valid;
    float trip_voltage_v;

    uint64_t passive_rpm_us;
    uint64_t passive_accel_us;
    uint64_t passive_torque_us;
    uint64_t passive_speed_us;
    uint64_t passive_coolant_us;
    uint64_t passive_odo_us;
    uint64_t passive_soc_us;
    uint64_t passive_volt_us;
    uint64_t passive_cvt_us;
    uint64_t passive_gear_us;
    uint64_t passive_tpms_us;
    uint64_t passive_skin_status_us;
    uint64_t passive_dimmer_status_us;
    uint64_t passive_daynight_cluster_us;
    uint64_t passive_brake_us;
    uint64_t passive_epb_us;
    bool fuel_inj_prev_valid;
    uint8_t fuel_inj_prev_raw;
    uint32_t fuel_inj_acc_raw;
    uint64_t fuel_inj_prev_us;
    uint64_t usm_soc_us;
    uint64_t usm_volt_us;
} vehicle_telemetry_t;

typedef enum {
    KOLEOS_UDS_OK = 0,
    KOLEOS_UDS_NEGATIVE,
    KOLEOS_UDS_MALFORMED,
    KOLEOS_UDS_DID_MISMATCH
} koleos_uds_status_t;

typedef struct {
    uint16_t req_id;
    uint16_t rsp_id;
    uint16_t did;
    uint8_t min_payload;
} koleos_uds_job_t;

void vehicle_telemetry_init(vehicle_telemetry_t *t);
void vehicle_telemetry_note_rx(vehicle_telemetry_t *t, uint64_t now_us);
void vehicle_telemetry_update_trip_max(vehicle_telemetry_t *t);
uint8_t koleos_clamp_can_dlc(uint8_t dlc);

bool koleos_decode_passive(vehicle_telemetry_t *t, uint32_t can_id, const uint8_t *data, uint8_t dlc);

void koleos_uds_build_request(uint16_t did, uint8_t out[8]);
koleos_uds_status_t koleos_isotp_parse_sf(const uint8_t *data, uint8_t dlc,
                                          uint8_t *payload, uint8_t payload_cap,
                                          uint8_t *payload_len);
koleos_uds_status_t koleos_uds_parse_read_response(const uint8_t *data, uint8_t dlc,
                                                   uint16_t expected_did,
                                                   uint8_t *payload, uint8_t payload_cap,
                                                   uint8_t *payload_len);
bool koleos_uds_did_from_frame(const uint8_t *data, uint8_t dlc, uint16_t *did);
bool koleos_uds_apply_payload(vehicle_telemetry_t *t, uint16_t rsp_id, uint16_t did,
                              const uint8_t *payload, uint8_t payload_len);

const koleos_uds_job_t *koleos_uds_jobs(size_t *count);
const char *koleos_gear_label(koleos_gear_t gear);
const char *koleos_drive_mode_label(koleos_drive_mode_t mode);
koleos_cluster_skin_t koleos_resolve_p1_skin(const vehicle_telemetry_t *t);
uint8_t koleos_resolve_p1_color(const vehicle_telemetry_t *t);
const char *koleos_p1_status_label(const vehicle_telemetry_t *t);

typedef enum {
    KOLEOS_SHIFT_NONE = 0,
    KOLEOS_SHIFT_HOLD = 1,
    KOLEOS_SHIFT_UP = 2,
    KOLEOS_SHIFT_UP_URGENT = 3,
    KOLEOS_SHIFT_DOWN = 4
} koleos_shift_hint_t;

typedef enum {
    KOLEOS_SHIFT_MODE_ECO = 0,       /* Daily smooth/eco: 2000-2300 rpm upshift */
    KOLEOS_SHIFT_MODE_NORM = 1,      /* Moderate accel: ~2800 rpm upshift */
    KOLEOS_SHIFT_MODE_POWER = 2,     /* Overtake/WOT (>=65% pedal): 4500-5500 up, 3200 down */
    KOLEOS_SHIFT_MODE_ENG_BRAKE = 3, /* Downhill engine braking: hold up to 4500 rpm */
    KOLEOS_SHIFT_MODE_CVT_PROT = 4   /* CVT oil >=110 C protection: early upshift <=2500 rpm */
} koleos_shift_mode_t;

typedef struct {
    koleos_shift_hint_t hint;
    koleos_shift_mode_t mode;
    uint8_t current_gear_num; /* 1..8 when M1..M8, 0 otherwise */
    uint8_t target_gear_num;  /* Suggested target gear 1..7, 0 if N/A */
    uint8_t ref_spd_min_kmh;  /* Cruise/reference speed low end for current gear */
    uint8_t ref_spd_max_kmh;  /* Reference speed high end for current gear (0 = top gear 90+) */
    bool cvt_overtemp;        /* True when CVT oil temp >= 110 C */
    bool tcc_locked_est;      /* Estimated JF016E TCC lock-up (true when speed >= 25 km/h) */
    float up_rpm;
    float down_rpm;
} koleos_shift_advice_t;

typedef struct {
    bool initialized;
    bool prev_manual;
    bool prev_drive_mode_valid;
    uint8_t prev_drive_mode;
    bool prev_eco_pulse_valid;
    uint32_t prev_eco_pulse_seq;
    bool saw_engine_running;
    bool auto_p6_active;
    uint32_t engine_off_since_ms;
    bool prev_summary;
} koleos_auto_page_t;

bool koleos_gear_is_manual(koleos_gear_t gear);
void koleos_eval_shift(const vehicle_telemetry_t *t, koleos_shift_hint_t prev_hint,
                       koleos_shift_advice_t *out);
void koleos_auto_page_init(koleos_auto_page_t *state);
int koleos_auto_page_step(koleos_auto_page_t *state, const vehicle_telemetry_t *t,
                          bool in_summary, bool ota_active, bool boot_done,
                          uint32_t now_ms);

typedef enum {
    KOLEOS_SWC_NONE = 0,
    KOLEOS_SWC_NEXT_PAGE = 1,
    KOLEOS_SWC_PREV_PAGE = 2,
    KOLEOS_SWC_HOME_P1 = 3
} koleos_swc_action_t;

typedef struct {
    bool initialized;
    bool seq_initialized;
    uint32_t last_next_seq;
    uint32_t last_prev_seq;
    uint8_t pending_btn;       /* 0=none, 1=plus, 2=minus */
    uint8_t stable_btn;
    uint32_t pending_since_ms;
    uint32_t press_since_ms;
    bool long_fired;
} koleos_swc_state_t;

void koleos_swc_init(koleos_swc_state_t *state);
koleos_swc_action_t koleos_swc_step(koleos_swc_state_t *state, const vehicle_telemetry_t *t,
                                    bool blocked, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
