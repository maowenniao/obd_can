#include "koleos_protocol.h"

#include <string.h>

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static int16_t be16s(const uint8_t *p)
{
    return (int16_t)be16(p);
}

static void set_f(koleos_sig_f_t *s, float v)
{
    s->valid = true;
    s->value = v;
}

/* DDT bit fields: start at the MSB of byte i, skip bitoffset bits, take bitlen bits. */
static bool extract_bits(const uint8_t *data, uint8_t dlc, uint8_t i, uint8_t bitoffset,
                         uint8_t bitlen, uint32_t *out)
{
    if (data == NULL || out == NULL || bitlen == 0 || bitlen > 32 || bitoffset > 7) {
        return false;
    }
    uint16_t start = (uint16_t)i * 8u + bitoffset;
    uint16_t end = (uint16_t)(start + bitlen);
    uint16_t req_bytes = (uint16_t)((end + 7u) / 8u);
    if ((uint16_t)dlc < req_bytes) {
        return false;
    }
    uint32_t v = 0;
    for (uint8_t k = 0; k < bitlen; ++k) {
        uint16_t bit = (uint16_t)(start + k);
        uint8_t byte = (uint8_t)(bit / 8u);
        uint8_t shift = (uint8_t)(7u - (bit % 8u));
        v = (v << 1) | (uint32_t)((data[byte] >> shift) & 1u);
    }
    *out = v;
    return true;
}

static uint64_t stamp_of(const vehicle_telemetry_t *t)
{
    return t->last_rx_us ? t->last_rx_us : 1ull;
}

static bool passive_fresh(const vehicle_telemetry_t *t, uint64_t stamp)
{
    if (stamp == 0) {
        return false;
    }
    uint64_t now = stamp_of(t);
    if (now < stamp) {
        return true;
    }
    return (now - stamp) < KOLEOS_PASSIVE_HOLD_US;
}

static void set_gear(vehicle_telemetry_t *t, koleos_gear_t gear, bool valid)
{
    t->gear = valid ? gear : KOLEOS_GEAR_UNKNOWN;
    t->gear_valid = valid;
}

void vehicle_telemetry_init(vehicle_telemetry_t *t)
{
    memset(t, 0, sizeof(*t));
    t->gear = KOLEOS_GEAR_UNKNOWN;
    t->cluster_skin = KOLEOS_SKIN_NORMAL;
    for (int i = 0; i < KOLEOS_TIRE_COUNT; ++i) {
        t->tire[i].pressure_raw = KOLEOS_TPMS_OFFLINE_RAW;
    }
}

uint8_t koleos_clamp_can_dlc(uint8_t dlc)
{
    return (dlc > KOLEOS_CAN_MAX_DLC) ? (uint8_t)KOLEOS_CAN_MAX_DLC : dlc;
}

void vehicle_telemetry_note_rx(vehicle_telemetry_t *t, uint64_t now_us)
{
    t->last_rx_us = now_us;
    t->frame_count++;
}

void vehicle_telemetry_update_trip_max(vehicle_telemetry_t *t)
{
    if (t->coolant_c.valid) {
        if (!t->max_coolant_valid || t->coolant_c.value > t->max_coolant_c) {
            t->max_coolant_c = t->coolant_c.value;
            t->max_coolant_valid = true;
        }
    }
    if (t->cvt_oil_c.valid) {
        if (!t->max_cvt_valid || t->cvt_oil_c.value > t->max_cvt_c) {
            t->max_cvt_c = t->cvt_oil_c.value;
            t->max_cvt_valid = true;
        }
    }
    if (t->module_voltage_v.valid) {
        t->trip_voltage_v = t->module_voltage_v.value;
        t->trip_voltage_valid = true;
    }
}

static bool decode_gear_display(uint8_t raw, koleos_gear_t *gear)
{
    switch (raw) {
    case 1: *gear = KOLEOS_GEAR_P; return true;
    case 2: *gear = KOLEOS_GEAR_R; return true;
    case 3: *gear = KOLEOS_GEAR_N; return true;
    case 4: *gear = KOLEOS_GEAR_D; return true;
    case 5: *gear = KOLEOS_GEAR_S; return true;
    case 6: *gear = KOLEOS_GEAR_L; return true;
    default:
        if (raw >= 16 && raw <= 23) {
            *gear = (koleos_gear_t)raw;
            return true;
        }
        return false;
    }
}

static void apply_tpms_wheel(koleos_tire_t *tire, uint8_t status, uint8_t raw)
{
    tire->status = status;
    /* 0x549 status 1 = no pressure information; real-car parked frames also
     * send status 0 with raw 0xFF (unavailable/offline). */
    if (status == 1 || raw == KOLEOS_TPMS_OFFLINE_RAW) {
        tire->online = false;
        tire->pressure_valid = false;
        tire->pressure_bar = 0.0f;
        tire->pressure_raw = KOLEOS_TPMS_OFFLINE_RAW;
        return;
    }
    tire->online = true;
    tire->pressure_valid = true;
    tire->pressure_raw = raw;
    tire->pressure_bar = (float)raw * 0.03f; /* raw * 30 mbar */
}

/* CAN002.CSV confirmed 22 41 02 maps slot -> KOLEOS_TIRE_* directly
 * (slot 1 -> pos 3 = RL: 0x549 B4=0x4C 2.28 bar matched 8012=0x0131 2.2875 bar). */
static void sync_tpms_slot_to_tire(vehicle_telemetry_t *t, int slot)
{
    if (!t->tpms_pos_valid || slot < 0 || slot >= KOLEOS_TPMS_SLOT_COUNT) {
        return;
    }
    uint8_t pos = t->tpms_pos[slot];
    if (pos >= KOLEOS_TIRE_COUNT) {
        return;
    }
    const koleos_tpms_slot_t *s = &t->tpms_slot[slot];
    koleos_tire_t *tire = &t->tire[pos];
    if (s->temp_valid) {
        tire->temp_valid = true;
        tire->temp_c = s->temp_c;
    }
    if (s->pressure_valid && (!passive_fresh(t, t->passive_tpms_us) || !tire->pressure_valid)) {
        tire->online = true;
        tire->pressure_valid = true;
        tire->pressure_bar = s->pressure_bar;
    }
}

bool koleos_decode_passive(vehicle_telemetry_t *t, uint32_t can_id, const uint8_t *data, uint8_t dlc)
{
    if (t == NULL || data == NULL) {
        return false;
    }
    dlc = koleos_clamp_can_dlc(dlc);

    uint32_t raw = 0;
    uint64_t now = stamp_of(t);

    switch (can_id) {
    case KOLEOS_ID_ENGINE:
        if (!extract_bits(data, dlc, 0, 0, 16, &raw)) {
            return false;
        }
        set_f(&t->rpm, (float)raw * 0.125f);
        t->passive_rpm_us = now;
        if (!extract_bits(data, dlc, 2, 0, 12, &raw)) {
            return false;
        }
        set_f(&t->torque_nm, (float)raw * 0.5f - 400.0f);
        t->passive_torque_us = now;
        if (!extract_bits(data, dlc, 5, 0, 10, &raw)) {
            return false;
        }
        set_f(&t->accel_pct, (float)raw * 0.125f);
        t->passive_accel_us = now;
        return true;

    case KOLEOS_ID_PT_SETPOINT:
        if (!extract_bits(data, dlc, 2, 0, 10, &raw)) {
            return false;
        }
        set_f(&t->pt_setpoint_pct, (float)raw * 0.125f);
        return true;

    case KOLEOS_ID_STEERING: {
        if (dlc < 4) {
            return false;
        }
        uint16_t angle_raw = be16(&data[0]);
        uint16_t rate_raw = be16(&data[2]);
        if (angle_raw == KOLEOS_STEER_INVALID_RAW) {
            t->steer_deg.valid = false;
        } else {
            set_f(&t->steer_deg, (float)angle_raw * 0.1f - 3276.7f);
        }
        if (rate_raw == KOLEOS_STEER_INVALID_RAW) {
            t->steer_rate_dps.valid = false;
        } else {
            set_f(&t->steer_rate_dps, (float)rate_raw * 0.1f - 3276.7f);
        }
        return true;
    }

    case KOLEOS_ID_WHEEL_FRONT:
        if (dlc < 6) {
            return false;
        }
        set_f(&t->wheel_fr_rpm, (float)be16(&data[0]) * 0.0417f);
        set_f(&t->wheel_fl_rpm, (float)be16(&data[2]) * 0.0417f);
        set_f(&t->speed_kmh, (float)be16(&data[4]) * 0.01f);
        t->passive_speed_us = now;
        return true;

    case KOLEOS_ID_WHEEL_REAR:
        if (dlc < 6) {
            return false;
        }
        set_f(&t->wheel_rl_rpm, (float)be16(&data[0]) * 0.0417f);
        set_f(&t->wheel_rr_rpm, (float)be16(&data[2]) * 0.0417f);
        set_f(&t->ref_speed_kmh, (float)be16(&data[4]) * 0.01f);
        if (!passive_fresh(t, t->passive_speed_us)) {
            set_f(&t->speed_kmh, t->ref_speed_kmh.value);
        }
        return true;

    case KOLEOS_ID_GEAR_LEVER:
        if (!extract_bits(data, dlc, 5, 4, 4, &raw)) {
            return false;
        }
        if (passive_fresh(t, t->passive_gear_us)) {
            return true;
        }
        if (raw <= 3) {
            set_gear(t, (koleos_gear_t)raw, true);
        } else if (raw == 11) {
            set_gear(t, KOLEOS_GEAR_M, true);
        } else {
            set_gear(t, KOLEOS_GEAR_UNKNOWN, false);
        }
        return true;

    case KOLEOS_ID_RANGE:
        if (!extract_bits(data, dlc, 4, 5, 3, &raw)) {
            return false;
        }
        /* Real-car CAN002.CSV: 0x194 B5 top 2 bits echo brake switch 1:1 with
         * 0x454 B2 (0b11 / 0xD0 = released, 0b00 / 0x10 = pressed). Keep
         * optional so legacy 5-byte frames still decode cleanly. */
        if (dlc >= 6 && !passive_fresh(t, t->passive_brake_us)) {
            uint8_t brk = (uint8_t)((data[5] >> 6) & 0x03u);
            if (brk == 0x00u) {
                t->brake_valid = true;
                t->brake_pressed = true;
            } else if (brk == 0x03u) {
                t->brake_valid = true;
                t->brake_pressed = false;
            }
        }
        if (passive_fresh(t, t->passive_gear_us) &&
            (t->gear == KOLEOS_GEAR_S || t->gear == KOLEOS_GEAR_L ||
             (t->gear >= KOLEOS_GEAR_M1 && t->gear <= KOLEOS_GEAR_M8))) {
            return true;
        }
        if (raw <= 4) {
            set_gear(t, (koleos_gear_t)raw, true);
            t->passive_gear_us = now;
        } else if (!passive_fresh(t, t->passive_gear_us)) {
            set_gear(t, KOLEOS_GEAR_UNKNOWN, false);
        }
        return true;

    case KOLEOS_ID_GEAR_DISPLAY: {
        /* File lists 5 bits at i0 and no bitoffset; DDT default bitoffset is 0. */
        if (!extract_bits(data, dlc, 0, 0, 5, &raw)) {
            return false;
        }
        koleos_gear_t gear = KOLEOS_GEAR_UNKNOWN;
        if (decode_gear_display((uint8_t)raw, &gear)) {
            set_gear(t, gear, true);
            t->passive_gear_us = now;
        } else if (!passive_fresh(t, t->passive_gear_us) || t->gear == KOLEOS_GEAR_UNKNOWN) {
            set_gear(t, KOLEOS_GEAR_UNKNOWN, false);
        }
        return true;
    }

    case KOLEOS_ID_COOLANT:
        if (dlc < 1) {
            return false;
        }
        set_f(&t->coolant_c, (float)data[0] - 40.0f);
        t->passive_coolant_us = now;
        return true;

    case KOLEOS_ID_FUEL_INJ:
        if (dlc < 1) {
            return false;
        }
        set_f(&t->fuel_inj_mm3, (float)data[0] * 80.0f);
        /* Real-car CAN002.CSV: B0 is a modulo-256 cumulative fuel injection
         * counter (80 mm3/LSB). Integrate over >=1 s windows for smooth L/h. */
        if (!t->fuel_inj_prev_valid || now <= t->fuel_inj_prev_us ||
            (now - t->fuel_inj_prev_us) > KOLEOS_FUEL_INJ_GAP_US) {
            t->fuel_inj_prev_valid = true;
            t->fuel_inj_prev_raw = data[0];
            t->fuel_inj_acc_raw = 0u;
            t->fuel_inj_prev_us = now;
            t->fuel_rate_lph.valid = false;
        } else {
            uint8_t delta = (uint8_t)(data[0] - t->fuel_inj_prev_raw);
            t->fuel_inj_prev_raw = data[0];
            t->fuel_inj_acc_raw += delta;
            uint64_t dt_us = now - t->fuel_inj_prev_us;
            if (dt_us >= KOLEOS_FUEL_INJ_WINDOW_US) {
                float dt_s = (float)dt_us * 1e-6f;
                float lph = (float)t->fuel_inj_acc_raw * KOLEOS_FUEL_INJ_LSB_TO_LPH / dt_s;
                if (lph >= 0.0f && lph <= 80.0f) {
                    set_f(&t->fuel_rate_lph, lph);
                }
                t->fuel_inj_acc_raw = 0u;
                t->fuel_inj_prev_us = now;
            }
        }
        return true;

    case KOLEOS_ID_ODOMETER: {
        if (dlc < 3) {
            return false;
        }
        uint32_t km = ((uint32_t)data[0] << 16) | ((uint32_t)data[1] << 8) | data[2];
        if (km == 0xFFFFFFu) {
            return false;
        }
        t->odometer_km.valid = true;
        t->odometer_km.value = km;
        t->passive_odo_us = now;
        return true;
    }

    case KOLEOS_ID_DISTANCE_TOTAL: {
        /* Real-car verified (CAN001.CSV): 07 AF 0C 61 00 -> i0 bo0 bl28 = 8057030 (*0.01 = 80570.30 km),
         * matching UDS 0x763 22 02 07 = 0x013ABA (80570 km). */
        if (!extract_bits(data, dlc, 0, 0, 28, &raw) ||
            raw == KOLEOS_DISTANCE_TOTAL_INVALID) {
            return false;
        }
        t->odometer_km.valid = true;
        t->odometer_km.value = raw / 100u;
        t->passive_odo_us = now;
        return true;
    }

    case KOLEOS_ID_FUEL:
        if (!extract_bits(data, dlc, 4, 1, 7, &raw)) {
            t->fuel_raw_l.valid = false;
            return false;
        }
        set_f(&t->fuel_raw_l, (float)raw);
        /* CLUSTER_R1 len=7 also carries DayNightStatusForBacklights (byte 5, bit 6, 1 bit).
         * Keep optional so legacy 5-byte fuel frames continue to decode cleanly. */
        if (extract_bits(data, dlc, 5, 6, 1, &raw)) {
            t->day_night_valid = true;
            t->is_night = (raw != 0u);
            t->passive_daynight_cluster_us = now;
        }
        return true;

    case KOLEOS_ID_TPMS: {
        uint32_t st_rr = 0, st_rl = 0, st_fr = 0, st_fl = 0;
        if (dlc < 6 ||
            !extract_bits(data, dlc, 0, 2, 3, &st_rr) ||
            !extract_bits(data, dlc, 0, 5, 3, &st_rl) ||
            !extract_bits(data, dlc, 1, 0, 3, &st_fr) ||
            !extract_bits(data, dlc, 1, 3, 3, &st_fl)) {
            return false;
        }
        apply_tpms_wheel(&t->tire[KOLEOS_TIRE_FL], (uint8_t)st_fl, data[2]);
        apply_tpms_wheel(&t->tire[KOLEOS_TIRE_FR], (uint8_t)st_fr, data[3]);
        apply_tpms_wheel(&t->tire[KOLEOS_TIRE_RL], (uint8_t)st_rl, data[4]);
        apply_tpms_wheel(&t->tire[KOLEOS_TIRE_RR], (uint8_t)st_rr, data[5]);
        t->passive_tpms_us = now;
        return true;
    }

    case KOLEOS_ID_SOC:
        if (!extract_bits(data, dlc, 2, 2, 6, &raw)) {
            return false;
        }
        set_f(&t->battery_soc_pct, (float)raw * 0.5f + 69.0f);
        t->passive_soc_us = now;
        return true;

    case KOLEOS_ID_BATT_VOLT:
        if (dlc < 2) {
            return false;
        }
        set_f(&t->module_voltage_v, (float)data[1] * 0.06f + 6.0f);
        t->passive_volt_us = now;
        return true;

    case KOLEOS_ID_CVT_OIL:
        if (dlc < 1) {
            return false;
        }
        set_f(&t->cvt_oil_c, (float)data[0] - 40.0f);
        t->passive_cvt_us = now;
        return true;

    case KOLEOS_ID_CLUSTER_R4: {
        uint32_t skin_raw = 0;
        uint32_t dim_raw = 0;
        if (!extract_bits(data, dlc, 0, 0, 2, &skin_raw) ||
            !extract_bits(data, dlc, 1, 0, 6, &dim_raw)) {
            return false;
        }
        t->cluster_skin_valid = true;
        t->cluster_skin = (koleos_cluster_skin_t)(skin_raw & 0x03u);
        t->passive_skin_status_us = now;
        {
            float pct = (float)dim_raw * 5.0f;
            if (pct > 100.0f) {
                pct = 100.0f;
            }
            set_f(&t->dimmer_pct, pct);
            t->passive_dimmer_status_us = now;
        }
        return true;
    }

    case KOLEOS_ID_LIGHT_STATUS:
        /* Real-car CAN002.CSV: 0x453 B1 carries solid turn-signal active bits
         * (0x08 / bit3, 0x10 / bit4) plus synced flash bits (0x01, 0x02 also
         * mirrored on 0x458 B3). Use the solid active bits so the UI's own
         * blink timer never aliases. Group A (0x08/0x01) fired while exiting
         * a right turn (ang -257 -> -15 deg) -> mapped to right; verify polarity. */
        if (dlc < 2) {
            return false;
        }
        t->turn_right_valid = true;
        t->turn_right_on = ((data[1] & 0x08u) != 0u);
        t->turn_left_valid = true;
        t->turn_left_on = ((data[1] & 0x10u) != 0u);
        return true;

    case KOLEOS_ID_BRAKE_STATUS:
        /* Real-car CAN002.CSV: 0x454 B2 = 0x20 released, 0x40 debounce
         * transition (10-40 ms), 0x80 pressed (0 frames overlapped accel > 0). */
        if (dlc < 3) {
            return false;
        }
        if (data[2] == 0x80u) {
            t->brake_valid = true;
            t->brake_pressed = true;
            t->passive_brake_us = now;
        } else if (data[2] == 0x20u) {
            t->brake_valid = true;
            t->brake_pressed = false;
            t->passive_brake_us = now;
        } else if (data[2] == 0x40u && t->brake_valid) {
            t->passive_brake_us = now;
        }
        return true;

    case KOLEOS_ID_BCM_STATUS_R1:
        if (!extract_bits(data, dlc, 7, 1, 1, &raw)) {
            return false;
        }
        if (!passive_fresh(t, t->passive_daynight_cluster_us)) {
            t->day_night_valid = true;
            t->is_night = (raw != 0u);
        }
        return true;

    case KOLEOS_ID_USER_PREF_R2: {
        uint32_t skin_req = 0;
        uint32_t dim_req = 0;
        if (!extract_bits(data, dlc, 0, 1, 3, &skin_req) ||
            !extract_bits(data, dlc, 5, 2, 6, &dim_req)) {
            return false;
        }
        if (skin_req >= 1u && skin_req <= 4u &&
            !passive_fresh(t, t->passive_skin_status_us)) {
            t->cluster_skin_valid = true;
            t->cluster_skin = (koleos_cluster_skin_t)(skin_req - 1u);
        }
        if (!passive_fresh(t, t->passive_dimmer_status_us)) {
            float pct = (float)dim_req * 5.0f;
            if (pct > 100.0f) {
                pct = 100.0f;
            }
            set_f(&t->dimmer_pct, pct);
        }
        return true;
    }

    case KOLEOS_ID_MM_MMI_R1: {
        uint32_t col_raw = 0;
        uint32_t int_raw = 0;
        if (!extract_bits(data, dlc, 3, 1, 4, &col_raw) ||
            !extract_bits(data, dlc, 3, 5, 5, &int_raw)) {
            return false;
        }
        if (col_raw >= 1u && col_raw <= 15u) {
            t->ambi_color_valid = true;
            t->ambi_color = (uint8_t)col_raw;
        } else {
            t->ambi_color_valid = false;
            t->ambi_color = 0u;
        }
        {
            float pct = (float)int_raw * 5.0f;
            if (pct > 100.0f) {
                pct = 100.0f;
            }
            set_f(&t->ambi_intensity_pct, pct);
        }
        return true;
    }

    default:
        return false;
    }
}

void koleos_uds_build_request(uint16_t did, uint8_t out[8])
{
    memset(out, 0, 8);
    out[0] = 0x03;
    out[1] = KOLEOS_UDS_SID_READ;
    out[2] = (uint8_t)(did >> 8);
    out[3] = (uint8_t)(did & 0xFFu);
}

koleos_uds_status_t koleos_isotp_parse_sf(const uint8_t *data, uint8_t dlc,
                                          uint8_t *payload, uint8_t payload_cap,
                                          uint8_t *payload_len)
{
    if (data == NULL || payload == NULL || payload_len == NULL) {
        return KOLEOS_UDS_MALFORMED;
    }
    dlc = koleos_clamp_can_dlc(dlc);
    if (dlc < 1) {
        return KOLEOS_UDS_MALFORMED;
    }
    if ((data[0] & 0xF0u) != 0x00u) {
        return KOLEOS_UDS_MALFORMED;
    }
    uint8_t len = (uint8_t)(data[0] & 0x0Fu);
    if (len == 0 || len > 7 || dlc < (uint8_t)(1u + len)) {
        return KOLEOS_UDS_MALFORMED;
    }
    if (len > payload_cap) {
        return KOLEOS_UDS_MALFORMED;
    }
    memcpy(payload, &data[1], len);
    *payload_len = len;
    return KOLEOS_UDS_OK;
}

koleos_uds_status_t koleos_uds_parse_read_response(const uint8_t *data, uint8_t dlc,
                                                   uint16_t expected_did,
                                                   uint8_t *payload, uint8_t payload_cap,
                                                   uint8_t *payload_len)
{
    uint8_t sf[7];
    uint8_t sf_len = 0;
    koleos_uds_status_t st = koleos_isotp_parse_sf(data, dlc, sf, sizeof(sf), &sf_len);
    if (st != KOLEOS_UDS_OK) {
        return st;
    }
    if (sf_len >= 3 && sf[0] == KOLEOS_UDS_SID_NEG) {
        return KOLEOS_UDS_NEGATIVE;
    }
    if (sf_len < 3 || sf[0] != KOLEOS_UDS_SID_POS) {
        return KOLEOS_UDS_MALFORMED;
    }
    uint16_t did = (uint16_t)(((uint16_t)sf[1] << 8) | sf[2]);
    if (did != expected_did) {
        return KOLEOS_UDS_DID_MISMATCH;
    }
    uint8_t n = (uint8_t)(sf_len - 3u);
    if (n > payload_cap) {
        return KOLEOS_UDS_MALFORMED;
    }
    if (n > 0) {
        memcpy(payload, &sf[3], n);
    }
    *payload_len = n;
    return KOLEOS_UDS_OK;
}

bool koleos_uds_did_from_frame(const uint8_t *data, uint8_t dlc, uint16_t *did)
{
    uint8_t sf[7];
    uint8_t sf_len = 0;
    if (did == NULL) {
        return false;
    }
    if (koleos_isotp_parse_sf(data, dlc, sf, sizeof(sf), &sf_len) != KOLEOS_UDS_OK) {
        return false;
    }
    if (sf_len < 3 || sf[0] != KOLEOS_UDS_SID_POS) {
        return false;
    }
    *did = (uint16_t)(((uint16_t)sf[1] << 8) | sf[2]);
    return true;
}

static int bcm_press_slot(uint16_t did)
{
    switch (did) {
    case KOLEOS_DID_BCM_PRESS_0: return 0;
    case KOLEOS_DID_BCM_PRESS_1: return 1;
    case KOLEOS_DID_BCM_PRESS_2: return 2;
    case KOLEOS_DID_BCM_PRESS_3: return 3;
    default: return -1;
    }
}

static int bcm_temp_slot(uint16_t did)
{
    switch (did) {
    case KOLEOS_DID_BCM_TEMP_0: return 0;
    case KOLEOS_DID_BCM_TEMP_1: return 1;
    case KOLEOS_DID_BCM_TEMP_2: return 2;
    case KOLEOS_DID_BCM_TEMP_3: return 3;
    default: return -1;
    }
}

bool koleos_uds_apply_payload(vehicle_telemetry_t *t, uint16_t rsp_id, uint16_t did,
                              const uint8_t *payload, uint8_t payload_len)
{
    if (t == NULL || payload == NULL) {
        return false;
    }

    if (rsp_id == KOLEOS_UDS_TCM_RSP) {
        if (did == KOLEOS_DID_TCM_CVT_OIL) {
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_cvt_us)) {
                set_f(&t->cvt_oil_c, (float)payload[0] - 40.0f);
            }
            return true;
        }
        if (did == KOLEOS_DID_TCM_GEAR) {
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_gear_us)) {
                koleos_gear_t gear = KOLEOS_GEAR_UNKNOWN;
                if (decode_gear_display(payload[0], &gear)) {
                    set_gear(t, gear, true);
                } else {
                    set_gear(t, KOLEOS_GEAR_UNKNOWN, false);
                }
            }
            return true;
        }
        return false;
    }

    if (rsp_id == KOLEOS_UDS_BCM_RSP) {
        int slot = bcm_press_slot(did);
        if (slot >= 0) {
            if (payload_len < 2) {
                return false;
            }
            uint16_t raw = be16(payload);
            t->tpms_slot[slot].pressure_raw = raw;
            /* Real-car BCM returns 0x03FF (10-bit max) when no valid reading is stored. */
            if (raw == KOLEOS_TPMS_UDS_PRESS_INVALID || raw == 0xFFFFu) {
                t->tpms_slot[slot].pressure_valid = false;
                t->tpms_slot[slot].pressure_bar = 0.0f;
            } else {
                t->tpms_slot[slot].pressure_valid = true;
                t->tpms_slot[slot].pressure_bar = (float)raw * 0.0075f; /* raw * 7.5 mBar */
                sync_tpms_slot_to_tire(t, slot);
            }
            return true;
        }
        slot = bcm_temp_slot(did);
        if (slot >= 0) {
            if (payload_len < 1) {
                return false;
            }
            t->tpms_slot[slot].temp_raw = payload[0];
            /* Real-car BCM returns 0x7F (127 -> 97 C) when no valid reading is stored. */
            if (payload[0] == KOLEOS_TPMS_UDS_TEMP_INVALID || payload[0] == 0xFFu) {
                t->tpms_slot[slot].temp_valid = false;
                t->tpms_slot[slot].temp_c = 0.0f;
            } else {
                t->tpms_slot[slot].temp_valid = true;
                t->tpms_slot[slot].temp_c = (float)payload[0] - 30.0f;
                sync_tpms_slot_to_tire(t, slot);
            }
            return true;
        }
        if (did == KOLEOS_DID_BCM_TPMS_STATE) {
            if (payload_len < 4) {
                return false;
            }
            memcpy(t->tpms_state, payload, 4);
            t->tpms_state_valid = true;
            return true;
        }
        if (did == KOLEOS_DID_BCM_TPMS_POS) {
            if (payload_len < 4) {
                return false;
            }
            memcpy(t->tpms_pos, payload, 4);
            t->tpms_pos_valid = true;
            for (int i = 0; i < KOLEOS_TPMS_SLOT_COUNT; ++i) {
                sync_tpms_slot_to_tire(t, i);
            }
            return true;
        }
        return false;
    }

    if (rsp_id == KOLEOS_UDS_USM_RSP) {
        if (did == KOLEOS_DID_USM_SOC) {
            if (payload_len < 2) {
                return false;
            }
            if (!passive_fresh(t, t->passive_soc_us)) {
                set_f(&t->battery_soc_pct, (float)be16(payload) * 0.01f);
                t->usm_soc_us = stamp_of(t);
            }
            return true;
        }
        if (did == KOLEOS_DID_USM_VOLT) {
            if (payload_len < 2) {
                return false;
            }
            if (!passive_fresh(t, t->passive_volt_us)) {
                set_f(&t->module_voltage_v, (float)be16(payload) * 0.001f);
                t->usm_volt_us = stamp_of(t);
            }
            return true;
        }
        return false;
    }

    if (rsp_id == KOLEOS_UDS_CLUSTER_RSP) {
        if (did == KOLEOS_DID_CLUSTER_ODO) {
            if (payload_len < 3) {
                return false;
            }
            uint32_t km = ((uint32_t)payload[0] << 16) |
                          ((uint32_t)payload[1] << 8) |
                          (uint32_t)payload[2];
            if (km == 0xFFFFFFu) {
                return false;
            }
            if (!passive_fresh(t, t->passive_odo_us)) {
                t->odometer_km.valid = true;
                t->odometer_km.value = km;
            }
            return true;
        }
        return false;
    }

    if (rsp_id == KOLEOS_UDS_ECM_RSP) {
        switch (did) {
        case KOLEOS_DID_ECM_RPM:
            if (payload_len < 2) {
                return false;
            }
            if (!passive_fresh(t, t->passive_rpm_us)) {
                set_f(&t->rpm, (float)be16(payload) * 12.5f);
            }
            return true;
        case KOLEOS_DID_ECM_COOLANT:
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_coolant_us)) {
                set_f(&t->coolant_c, (float)payload[0] - 50.0f);
            }
            return true;
        case KOLEOS_DID_ECM_VOLT:
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_volt_us) && !passive_fresh(t, t->usm_volt_us)) {
                set_f(&t->module_voltage_v, (float)payload[0] * 0.08f);
            }
            return true;
        case KOLEOS_DID_ECM_PEDAL:
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_accel_us)) {
                set_f(&t->accel_pct, (float)payload[0] / 2.0f);
            }
            return true;
        case KOLEOS_DID_ECM_TORQUE:
            if (payload_len < 2) {
                return false;
            }
            if (!passive_fresh(t, t->passive_torque_us)) {
                set_f(&t->torque_nm, ((float)be16(payload) - 800.0f) / 2.0f);
            }
            return true;
        case KOLEOS_DID_ECM_SOC:
            if (payload_len < 1) {
                return false;
            }
            if (!passive_fresh(t, t->passive_soc_us) && !passive_fresh(t, t->usm_soc_us)) {
                set_f(&t->battery_soc_pct, (float)payload[0] * 0.5f + 69.0f);
            }
            return true;
        case KOLEOS_DID_ECM_SPEED:
            if (payload_len < 2) {
                return false;
            }
            if (!passive_fresh(t, t->passive_speed_us)) {
                /* 4130 marks this DID signed; 5D07/5D0B mark it unsigned. Formula is raw/10. */
                set_f(&t->speed_kmh, (float)be16s(payload) / 10.0f);
            }
            return true;
        default:
            return false;
        }
    }

    return false;
}

static const koleos_uds_job_t k_jobs[] = {
    {KOLEOS_UDS_TCM_REQ, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_CVT_OIL, 1},
    {KOLEOS_UDS_TCM_REQ, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_GEAR, 1},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_0, 2},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_1, 2},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_2, 2},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_3, 2},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_0, 1},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_1, 1},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_2, 1},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_3, 1},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_STATE, 4},
    {KOLEOS_UDS_BCM_REQ, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_POS, 4},
    {KOLEOS_UDS_USM_REQ, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_SOC, 2},
    {KOLEOS_UDS_USM_REQ, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_VOLT, 2},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_RPM, 2},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_COOLANT, 1},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_VOLT, 1},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_PEDAL, 1},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_TORQUE, 2},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SOC, 1},
    {KOLEOS_UDS_ECM_REQ, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SPEED, 2},
    {KOLEOS_UDS_CLUSTER_REQ, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, 3},
};

const koleos_uds_job_t *koleos_uds_jobs(size_t *count)
{
    if (count) {
        *count = sizeof(k_jobs) / sizeof(k_jobs[0]);
    }
    return k_jobs;
}

const char *koleos_gear_label(koleos_gear_t gear)
{
    switch (gear) {
    case KOLEOS_GEAR_P: return "P";
    case KOLEOS_GEAR_R: return "R";
    case KOLEOS_GEAR_N: return "N";
    case KOLEOS_GEAR_D: return "D";
    case KOLEOS_GEAR_M: return "M";
    case KOLEOS_GEAR_S: return "S";
    case KOLEOS_GEAR_L: return "L";
    case KOLEOS_GEAR_M1: return "M1";
    case KOLEOS_GEAR_M2: return "M2";
    case KOLEOS_GEAR_M3: return "M3";
    case KOLEOS_GEAR_M4: return "M4";
    case KOLEOS_GEAR_M5: return "M5";
    case KOLEOS_GEAR_M6: return "M6";
    case KOLEOS_GEAR_M7: return "M7";
    case KOLEOS_GEAR_M8: return "M8";
    default: return "-";
    }
}
