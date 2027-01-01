#include "axp2101_decode.h"
#include "koleos_companion.h"
#include "koleos_demo.h"
#include "koleos_fsm.h"
#include "koleos_fuel.h"
#include "koleos_imu_math.h"
#include "koleos_lte_logic.h"
#include "koleos_ota_logic.h"
#include "koleos_protocol.h"
#include "koleos_remote_logic.h"
#include "koleos_stats.h"
#include "koleos_traffic_logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef NAN
#define NAN (0.0f / 0.0f)
#endif
#ifndef INFINITY
#define INFINITY (1.0f / 0.0f)
#endif

static int g_fails;
static int g_passes;

#define CHECK(cond) do { \
    if (cond) { g_passes++; } \
    else { \
        g_fails++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CHECK_NEAR(a, b, eps) CHECK(fabsf((a) - (b)) <= (eps))

static void copy_trunc_test(char *dst, size_t dst_len, const char *src)
{
    size_t n = 0;
    if (dst == NULL || dst_len == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    while (src[n] != '\0' && n + 1 < dst_len) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

static void rx(vehicle_telemetry_t *t, uint64_t now_us)
{
    vehicle_telemetry_note_rx(t, now_us);
}

static void test_passive_decoders(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 1000);

    /* 0x15C: RPM 8000*0.125=1000; torque 12-bit 0x960 *0.5-400=800; RawSensor 10-bit 0x200*0.125=64%. */
    uint8_t eng[] = {0x1F, 0x40, 0x96, 0x00, 0x00, 0x80, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_ENGINE, eng, 7));
    CHECK(t.rpm.valid);
    CHECK_NEAR(t.rpm.value, 1000.0f, 0.01f);
    CHECK_NEAR(t.torque_nm.value, 800.0f, 0.01f);
    CHECK_NEAR(t.accel_pct.value, 64.0f, 0.01f);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_ENGINE, eng, 6));

    /* Negative torque: raw 0 -> -400 Nm. 10-bit sensor uses i6 high bits. */
    uint8_t eng_neg[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_ENGINE, eng_neg, 7));
    CHECK_NEAR(t.torque_nm.value, -400.0f, 0.01f);
    CHECK_NEAR(t.accel_pct.value, 0.125f, 0.001f);

    uint8_t pt[] = {0x00, 0x00, 0x40, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_PT_SETPOINT, pt, 4));
    CHECK_NEAR(t.pt_setpoint_pct.value, 32.0f, 0.01f);

    /* Steering raw 0 -> -3276.7; raw 32767 -> 0.0. */
    uint8_t sas0[] = {0x00, 0x00, 0x7F, 0xFF};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_STEERING, sas0, 4));
    CHECK_NEAR(t.steer_deg.value, -3276.7f, 0.01f);
    CHECK_NEAR(t.steer_rate_dps.value, 0.0f, 0.01f);
    uint8_t sas[] = {0x80, 0x63, 0x7F, 0x9C}; /* 32867*0.1-3276.7=10.0; 32668*0.1-3276.7=-9.9 */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_STEERING, sas, 4));
    CHECK_NEAR(t.steer_deg.value, 10.0f, 0.05f);
    CHECK_NEAR(t.steer_rate_dps.value, -9.9f, 0.05f);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_STEERING, sas, 3));

    uint8_t front[] = {0x03, 0xE8, 0x03, 0xE8, 0x13, 0x88}; /* 1000 rpm, 50.00 km/h */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_WHEEL_FRONT, front, 6));
    CHECK_NEAR(t.wheel_fr_rpm.value, 41.7f, 0.01f);
    CHECK_NEAR(t.wheel_fl_rpm.value, 41.7f, 0.01f);
    CHECK_NEAR(t.speed_kmh.value, 50.00f, 0.001f);

    uint8_t rear[] = {0x01, 0xF4, 0x02, 0x58, 0x12, 0xC0}; /* RL 500, RR 600, ref 48.00 */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_WHEEL_REAR, rear, 6));
    CHECK_NEAR(t.wheel_rl_rpm.value, 20.85f, 0.01f);
    CHECK_NEAR(t.wheel_rr_rpm.value, 25.02f, 0.01f);
    CHECK_NEAR(t.ref_speed_kmh.value, 48.00f, 0.001f);
    CHECK_NEAR(t.speed_kmh.value, 50.00f, 0.001f); /* 0x29A still fresh */

    uint8_t range_d[] = {0x00, 0x00, 0x00, 0x00, 0x03};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_RANGE, range_d, 5));
    CHECK(t.gear_valid);
    CHECK(t.gear == KOLEOS_GEAR_D);
    CHECK(strcmp(koleos_gear_label(t.gear), "D") == 0);

    uint8_t range_bad[] = {0x00, 0x00, 0x00, 0x00, 0x07};
    rx(&t, 1000 + KOLEOS_PASSIVE_HOLD_US + 1);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_RANGE, range_bad, 5));
    CHECK(!t.gear_valid);

    uint8_t lever[] = {0, 0, 0, 0, 0, 0x0B};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_GEAR_LEVER, lever, 6));
    CHECK(t.gear_valid);
    CHECK(t.gear == KOLEOS_GEAR_M);
    uint8_t lever_na[] = {0, 0, 0, 0, 0, 0x0F};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_GEAR_LEVER, lever_na, 6));
    CHECK(!t.gear_valid);

    uint8_t disp[] = {0xA0}; /* 5-bit 0x14 = 20 = M5, bitoffset 0 */
    rx(&t, 3000000);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_GEAR_DISPLAY, disp, 1));
    CHECK(t.gear == KOLEOS_GEAR_M5);
    CHECK(strcmp(koleos_gear_label(t.gear), "M5") == 0);

    uint8_t cool[] = {120};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, cool, 1));
    CHECK_NEAR(t.coolant_c.value, 80.0f, 0.01f);
    uint8_t cool_neg[] = {10};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, cool_neg, 1));
    CHECK_NEAR(t.coolant_c.value, -30.0f, 0.01f);

    uint8_t inj[] = {5};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, inj, 1));
    CHECK_NEAR(t.fuel_inj_mm3.value, 400.0f, 0.01f);
    CHECK(!t.fuel_rate_lph.valid);

    uint8_t odo[] = {0x01, 0x02, 0x03};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_ODOMETER, odo, 3));
    CHECK(t.odometer_km.valid);
    CHECK(t.odometer_km.value == 0x010203u);
    uint8_t odo_sna[] = {0xFF, 0xFF, 0xFF};
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_ODOMETER, odo_sna, 3));
    CHECK(t.odometer_km.value == 0x010203u);

    /* Fuel: bitoffset 1, 7 bits. 0x4C -> 0x4C & 0x7F = 76 L. High bit ignored. */
    uint8_t fuel[] = {0x00, 0x00, 0x00, 0x00, 0xCC};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL, fuel, 5));
    CHECK(t.fuel_raw_l.valid);
    CHECK_NEAR(t.fuel_raw_l.value, 76.0f, 0.01f);
    uint8_t fuel_short[] = {0x00, 0x00, 0x00, 0x00};
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_FUEL, fuel_short, 4));
    CHECK(!t.fuel_raw_l.valid);

    /* TPMS status packing and *30 mbar. FL status 1 = no pressure info. */
    uint8_t tpms[] = {
        (uint8_t)((0u << 3) | 1u),          /* RR OK, RL no info */
        (uint8_t)((0u << 5) | (6u << 2)),   /* FR OK, FL underpressure */
        80, 90, 70, 60
    };
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_TPMS, tpms, 6));
    CHECK(t.tire[KOLEOS_TIRE_FR].pressure_valid);
    CHECK_NEAR(t.tire[KOLEOS_TIRE_FR].pressure_bar, 2.70f, 0.001f);
    CHECK(t.tire[KOLEOS_TIRE_FL].status == 6);
    CHECK_NEAR(t.tire[KOLEOS_TIRE_FL].pressure_bar, 2.40f, 0.001f);
    CHECK(!t.tire[KOLEOS_TIRE_RL].online);
    CHECK(t.tire[KOLEOS_TIRE_RL].pressure_raw == KOLEOS_TPMS_OFFLINE_RAW);
    CHECK_NEAR(t.tire[KOLEOS_TIRE_RR].pressure_bar, 1.80f, 0.001f);

    uint8_t soc[] = {0x00, 0x00, 0x14}; /* 6-bit 20 -> 79% */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SOC, soc, 3));
    CHECK_NEAR(t.battery_soc_pct.value, 79.0f, 0.01f);
    uint8_t soc_hi[] = {0x00, 0x00, 0xFF}; /* low 6 bits 63 -> 100.5 */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SOC, soc_hi, 3));
    CHECK_NEAR(t.battery_soc_pct.value, 100.5f, 0.01f);

    uint8_t volt[] = {0x00, 100};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BATT_VOLT, volt, 2));
    CHECK_NEAR(t.module_voltage_v.value, 12.0f, 0.001f);

    uint8_t cvt[] = {130};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CVT_OIL, cvt, 1));
    CHECK_NEAR(t.cvt_oil_c.value, 90.0f, 0.01f);

    CHECK(!koleos_decode_passive(&t, 0x181, fuel, 5));
    CHECK(!koleos_decode_passive(&t, 0x625, fuel, 5));
    CHECK(!koleos_decode_passive(&t, 0x123, fuel, 5));

    /* Frames with DLC > 8 must clamp to the classic CAN payload size. */
    CHECK(koleos_clamp_can_dlc(0) == 0);
    CHECK(koleos_clamp_can_dlc(8) == 8);
    CHECK(koleos_clamp_can_dlc(9) == 8);
    CHECK(koleos_clamp_can_dlc(15) == 8);
    CHECK(koleos_clamp_can_dlc(255) == 8);
    uint8_t cool_oversize[] = {120, 0, 0, 0, 0, 0, 0, 0};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, cool_oversize, 15));
    CHECK_NEAR(t.coolant_c.value, 80.0f, 0.01f);
    uint8_t isotp_oversize[] = {0x05, 0x62, 0x80, 0x0A, 0x01, 0x2C, 0x00, 0x00};
    uint8_t payload_oversize[8];
    uint8_t plen_oversize = 0;
    CHECK(koleos_uds_parse_read_response(isotp_oversize, 12, KOLEOS_DID_BCM_PRESS_0,
                                         payload_oversize, sizeof(payload_oversize),
                                         &plen_oversize) == KOLEOS_UDS_OK);
    CHECK(plen_oversize == 2);
}

static void test_uds_isotp(void)
{
    uint8_t req[8];
    koleos_uds_build_request(KOLEOS_DID_BCM_PRESS_0, req);
    CHECK(req[0] == 0x03 && req[1] == 0x22 && req[2] == 0x80 && req[3] == 0x0A);

    uint8_t pos[] = {0x05, 0x62, 0x80, 0x0A, 0x01, 0x2C, 0x00, 0x00};
    uint8_t payload[8];
    uint8_t plen = 0;
    CHECK(koleos_uds_parse_read_response(pos, 8, KOLEOS_DID_BCM_PRESS_0, payload, sizeof(payload), &plen) == KOLEOS_UDS_OK);
    CHECK(plen == 2);
    CHECK(payload[0] == 0x01 && payload[1] == 0x2C);

    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 5000);
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_0, payload, plen));
    CHECK(t.tpms_slot[0].pressure_valid);
    CHECK_NEAR(t.tpms_slot[0].pressure_bar, 300.0f * 0.0075f, 0.0001f);
    CHECK(!t.tire[KOLEOS_TIRE_FL].pressure_valid); /* slot order is not assumed */

    uint8_t temp_raw[] = {60};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_0, temp_raw, 1));
    CHECK_NEAR(t.tpms_slot[0].temp_c, 30.0f, 0.01f);
    uint8_t temp_neg[] = {10};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_3, temp_neg, 1));
    CHECK_NEAR(t.tpms_slot[3].temp_c, -20.0f, 0.01f);

    uint8_t state[] = {1, 2, 3, 4};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_STATE, state, 4));
    CHECK(t.tpms_state_valid && t.tpms_state[2] == 3);
    uint8_t posn[] = {0x11, 0x22, 0x33, 0x44};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_POS, posn, 4));
    CHECK(t.tpms_pos_valid && t.tpms_pos[0] == 0x11 && t.tpms_pos[3] == 0x44);
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_POS, posn, 3));

    uint8_t neg[] = {0x03, 0x7F, 0x22, 0x31, 0x00, 0x00, 0x00, 0x00};
    CHECK(koleos_uds_parse_read_response(neg, 8, KOLEOS_DID_BCM_PRESS_0, payload, sizeof(payload), &plen) == KOLEOS_UDS_NEGATIVE);

    uint8_t mismatch[] = {0x04, 0x62, 0x80, 0x12, 0xA8, 0x00, 0x00, 0x00};
    CHECK(koleos_uds_parse_read_response(mismatch, 8, KOLEOS_DID_BCM_PRESS_0, payload, sizeof(payload), &plen) == KOLEOS_UDS_DID_MISMATCH);

    uint8_t malformed[] = {0x10, 0x62, 0x80, 0x0A, 0xA8, 0x00, 0x00, 0x00};
    CHECK(koleos_uds_parse_read_response(malformed, 8, KOLEOS_DID_BCM_PRESS_0, payload, sizeof(payload), &plen) == KOLEOS_UDS_MALFORMED);

    uint8_t shortf[] = {0x04, 0x62, 0x80};
    CHECK(koleos_uds_parse_read_response(shortf, 3, KOLEOS_DID_BCM_PRESS_0, payload, sizeof(payload), &plen) == KOLEOS_UDS_MALFORMED);

    uint16_t did = 0;
    CHECK(koleos_uds_did_from_frame(pos, 8, &did));
    CHECK(did == KOLEOS_DID_BCM_PRESS_0);

    uint8_t cvt[] = {126}; /* 86 C */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_CVT_OIL, cvt, 1));
    CHECK_NEAR(t.cvt_oil_c.value, 86.0f, 0.01f);

    uint8_t gear[] = {18}; /* M3 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_GEAR, gear, 1));
    CHECK(t.gear == KOLEOS_GEAR_M3);
    uint8_t gear_off[] = {0};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_GEAR, gear_off, 1));
    CHECK(!t.gear_valid);

    uint8_t soc[] = {0x1F, 0x40}; /* 8000 * 0.01 = 80.00% */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_SOC, soc, 2));
    CHECK_NEAR(t.battery_soc_pct.value, 80.00f, 0.001f);
    uint8_t volt[] = {0x36, 0xB0}; /* 14000 * 0.001 = 14.000 V */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_VOLT, volt, 2));
    CHECK_NEAR(t.module_voltage_v.value, 14.000f, 0.0001f);

    uint8_t rpm[] = {0x00, 0x50}; /* 80 * 12.5 = 1000 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_RPM, rpm, 2));
    CHECK_NEAR(t.rpm.value, 1000.0f, 0.01f);
    uint8_t cool[] = {130}; /* 80 C, offset -50 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_COOLANT, cool, 1));
    CHECK_NEAR(t.coolant_c.value, 80.0f, 0.01f);
    uint8_t ecm_v[] = {100}; /* 8.00 V if applied */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_VOLT, ecm_v, 1));
    CHECK_NEAR(t.module_voltage_v.value, 14.000f, 0.001f); /* USM still fresh, ECM does not win */
    uint8_t pedal[] = {80};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_PEDAL, pedal, 1));
    CHECK_NEAR(t.accel_pct.value, 40.0f, 0.01f);
    uint8_t tq[] = {0x03, 0x84}; /* (900-800)/2 = 50 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_TORQUE, tq, 2));
    CHECK_NEAR(t.torque_nm.value, 50.0f, 0.01f);
    uint8_t tq_neg[] = {0x02, 0xBC}; /* (700-800)/2 = -50 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_TORQUE, tq_neg, 2));
    CHECK_NEAR(t.torque_nm.value, -50.0f, 0.01f);
    uint8_t ecm_soc[] = {10}; /* 74% if applied */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SOC, ecm_soc, 1));
    CHECK_NEAR(t.battery_soc_pct.value, 80.00f, 0.001f); /* USM holds */
    uint8_t spd[] = {0x01, 0xF4}; /* 500 / 10 = 50.0 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SPEED, spd, 2));
    CHECK_NEAR(t.speed_kmh.value, 50.0f, 0.01f);
    uint8_t spd_neg[] = {0xFF, 0xF6}; /* signed -10 / 10 = -1.0 on 4130 */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SPEED, spd_neg, 2));
    CHECK_NEAR(t.speed_kmh.value, -1.0f, 0.01f);

    uint8_t cl_odo[] = {0x01, 0x23, 0x45};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, cl_odo, 3));
    CHECK(t.odometer_km.valid);
    CHECK(t.odometer_km.value == 0x012345u);
    uint8_t cl_odo_sna[] = {0xFF, 0xFF, 0xFF};
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, cl_odo_sna, 3));
    CHECK(t.odometer_km.value == 0x012345u);
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, cl_odo, 2));
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, 0x2006, cl_odo, 3));

    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, 0x0142, ecm_v, 1));
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, 0x1101, cvt, 1));
    CHECK(!koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, 0x2001, payload, 2));

    vehicle_telemetry_update_trip_max(&t);
    CHECK(t.max_cvt_valid);
    CHECK_NEAR(t.max_cvt_c, 86.0f, 0.01f);
    CHECK(t.trip_voltage_valid);

    size_t n = 0;
    const koleos_uds_job_t *jobs = koleos_uds_jobs(&n);
    CHECK(n == 22);
    CHECK(jobs[0].req_id == KOLEOS_UDS_TCM_REQ);
    CHECK(jobs[0].did == KOLEOS_DID_TCM_CVT_OIL);
    CHECK(jobs[21].req_id == KOLEOS_UDS_CLUSTER_REQ);
    CHECK(jobs[21].rsp_id == KOLEOS_UDS_CLUSTER_RSP);
    CHECK(jobs[21].did == KOLEOS_DID_CLUSTER_ODO);
    CHECK(jobs[21].min_payload == 3);
}

static void test_multi_ecu_arbitration(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 10000);

    uint8_t cool[] = {120}; /* passive 80 C */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, cool, 1));
    uint8_t ecm_cool[] = {140}; /* would be 90 C if applied */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_COOLANT, ecm_cool, 1));
    CHECK_NEAR(t.coolant_c.value, 80.0f, 0.01f);

    uint8_t soc_p[] = {0x00, 0x00, 0x14}; /* 79% */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SOC, soc_p, 3));
    uint8_t usm_soc[] = {0x23, 0x28}; /* 90.00% */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_SOC, usm_soc, 2));
    CHECK_NEAR(t.battery_soc_pct.value, 79.0f, 0.01f);

    uint8_t cvt_p[] = {120}; /* 80 C */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CVT_OIL, cvt_p, 1));
    uint8_t cvt_u[] = {140};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_CVT_OIL, cvt_u, 1));
    CHECK_NEAR(t.cvt_oil_c.value, 80.0f, 0.01f);

    uint8_t range[] = {0, 0, 0, 0, 0x03};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_RANGE, range, 5));
    uint8_t tcm_gear[] = {2};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_GEAR, tcm_gear, 1));
    CHECK(t.gear == KOLEOS_GEAR_D);

    uint8_t odo_p[] = {0x00, 0xC3, 0x50}; /* 50000 km */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_ODOMETER, odo_p, 3));
    uint8_t odo_u[] = {0x01, 0x86, 0xA0}; /* 100000 km */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, odo_u, 3));
    CHECK(t.odometer_km.value == 50000u);

    /* After the passive hold expires, UDS fallback may write. */
    rx(&t, 10000 + KOLEOS_PASSIVE_HOLD_US + 1);
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_COOLANT, ecm_cool, 1));
    CHECK_NEAR(t.coolant_c.value, 90.0f, 0.01f);
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_USM_RSP, KOLEOS_DID_USM_SOC, usm_soc, 2));
    CHECK_NEAR(t.battery_soc_pct.value, 90.00f, 0.001f);
    uint8_t ecm_soc[] = {10}; /* 74% */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_ECM_RSP, KOLEOS_DID_ECM_SOC, ecm_soc, 1));
    CHECK_NEAR(t.battery_soc_pct.value, 90.00f, 0.001f); /* USM still preferred */
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_CVT_OIL, cvt_u, 1));
    CHECK_NEAR(t.cvt_oil_c.value, 100.0f, 0.01f);
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_TCM_RSP, KOLEOS_DID_TCM_GEAR, tcm_gear, 1));
    CHECK(t.gear == KOLEOS_GEAR_R);
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_CLUSTER_RSP, KOLEOS_DID_CLUSTER_ODO, odo_u, 3));
    CHECK(t.odometer_km.value == 100000u);
}

static void test_fuel_filter(void)
{
    koleos_fuel_filter_t f;
    koleos_fuel_init(&f);
    CHECK_NEAR(f.tank_capacity_l, 58.0f, 0.01f);

    koleos_fuel_view_t v;
    koleos_fuel_view(&f, &v);
    CHECK(v.show_dashes);
    CHECK(!v.show_numeric);

    /* 3 s moving average: 30, 40, 50 -> 40 after three samples in window. */
    koleos_fuel_push(&f, 0, true, 30.0f);
    koleos_fuel_push(&f, 200, true, 40.0f);
    koleos_fuel_push(&f, 400, true, 50.0f);
    koleos_fuel_view(&f, &v);
    CHECK(v.show_numeric);
    CHECK_NEAR(v.liters, 40.0f, 0.01f);
    CHECK_NEAR(v.percent, koleos_fuel_percent(40.0f, 58.0f), 0.05f);

    /* Old samples fall out of the 3 s window. */
    koleos_fuel_push(&f, 3600, true, 20.0f);
    koleos_fuel_view(&f, &v);
    CHECK_NEAR(v.liters, 20.0f, 0.01f);

    /* Missing frames must not zero the tank; after stale timeout show dashes. */
    koleos_fuel_tick(&f, 4000);
    koleos_fuel_view(&f, &v);
    CHECK(v.show_numeric);
    CHECK(v.liters > 1.0f);

    koleos_fuel_tick(&f, 5000);
    koleos_fuel_view(&f, &v);
    CHECK(v.show_dashes);
    CHECK(!v.show_numeric);
    CHECK(v.level == KOLEOS_FUEL_MISSING);

    /* Invalid push does not invent a low-fuel alarm. */
    koleos_fuel_reset(&f);
    koleos_fuel_push(&f, 0, false, 0.0f);
    koleos_fuel_view(&f, &v);
    CHECK(v.show_dashes);
    CHECK(!v.amber);
    CHECK(!v.red);

    /* Low fuel amber below 15% of 58 L = 8.7 L. */
    koleos_fuel_reset(&f);
    koleos_fuel_push(&f, 0, true, 8.0f);
    koleos_fuel_view(&f, &v);
    CHECK(v.amber);
    CHECK(v.level == KOLEOS_FUEL_LOW);

    /* Critical below 8% locks the numeric display. */
    koleos_fuel_reset(&f);
    koleos_fuel_push(&f, 0, true, 4.0f);
    koleos_fuel_view(&f, &v);
    CHECK(v.red);
    float locked = v.liters;
    koleos_fuel_push(&f, 200, true, 3.0f);
    koleos_fuel_view(&f, &v);
    CHECK(v.red);
    CHECK_NEAR(v.liters, locked, 0.01f);

    CHECK(koleos_fuel_range_km(32.5f, 8.5f) > 300.0f);
}

static void test_fsm(void)
{
    koleos_fsm_t fsm;
    koleos_fsm_init(&fsm);
    CHECK(fsm.state == KOLEOS_FSM_BOOT);

    koleos_fsm_on_can(&fsm, 100);
    koleos_fsm_tick(&fsm, 100);
    CHECK(fsm.state == KOLEOS_FSM_RUNNING);

    /* 9.9 s of silence stays running. */
    koleos_fsm_tick(&fsm, 100 + 9900);
    CHECK(fsm.state == KOLEOS_FSM_RUNNING);

    /* 10 consecutive seconds with no CAN -> summary. */
    koleos_fsm_tick(&fsm, 100 + 10000);
    CHECK(fsm.state == KOLEOS_FSM_SUMMARY);
    CHECK(fsm.show_summary);

    koleos_fsm_tick(&fsm, 100 + 10000 + 2499);
    CHECK(fsm.state == KOLEOS_FSM_SUMMARY);

    koleos_fsm_tick(&fsm, 100 + 10000 + 2500);
    CHECK(fsm.state == KOLEOS_FSM_FADE);
    CHECK(fsm.fade_active);

    koleos_fsm_tick(&fsm, 100 + 10000 + 2500 + 750);
    CHECK(fsm.state == KOLEOS_FSM_FADE);
    CHECK(fsm.fade_pct < 100);

    koleos_fsm_tick(&fsm, 100 + 10000 + 2500 + 1500);
    CHECK(fsm.state == KOLEOS_FSM_SLEEP);
    CHECK(fsm.request_twai_stop);
    CHECK(fsm.request_deep_sleep);
    CHECK(fsm.fade_pct == 0);

    /* CAN during summary returns to running. */
    koleos_fsm_init(&fsm);
    koleos_fsm_on_can(&fsm, 0);
    koleos_fsm_tick(&fsm, 10000);
    CHECK(fsm.state == KOLEOS_FSM_SUMMARY);
    koleos_fsm_on_can(&fsm, 11000);
    CHECK(fsm.state == KOLEOS_FSM_RUNNING);

    /* Demo hold never sleeps. */
    koleos_fsm_init(&fsm);
    koleos_fsm_set_demo_hold(&fsm, true);
    koleos_fsm_tick(&fsm, 20000);
    CHECK(fsm.state == KOLEOS_FSM_RUNNING);
    CHECK(!fsm.request_deep_sleep);

    /* OTA sleep hold blocks the 10 s no-CAN deep-sleep path. */
    koleos_fsm_init(&fsm);
    koleos_fsm_on_can(&fsm, 0);
    koleos_fsm_tick(&fsm, 0);
    koleos_fsm_set_sleep_hold(&fsm, true);
    koleos_fsm_tick(&fsm, 20000);
    CHECK(fsm.state == KOLEOS_FSM_RUNNING);
    CHECK(!fsm.request_deep_sleep);
    CHECK(!fsm.show_summary);
    koleos_fsm_set_sleep_hold(&fsm, false);
    koleos_fsm_tick(&fsm, 30000);
    CHECK(fsm.state == KOLEOS_FSM_SUMMARY);
}

static void test_demo_generator(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    koleos_demo_fill(&t, 1000);
    CHECK(t.rpm.valid);
    CHECK(t.speed_kmh.valid);
    CHECK(t.fuel_raw_l.valid);
    CHECK(t.gear_valid);
    CHECK(t.imu_valid);
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_ON);
    CHECK(t.start_stop_valid && !t.start_stop_off);
    CHECK_NEAR(t.total_g, koleos_imu_total_g(t.lat_g, t.lon_g), 0.001f);

    koleos_demo_fill(&t, 6500);
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_LIMITER);
    CHECK(t.start_stop_valid && t.start_stop_off);

    koleos_demo_fill(&t, 12500);
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_OFF);
    CHECK(t.start_stop_valid && !t.start_stop_off);
}

static void test_imu_raw_scale(void)
{
    CHECK_NEAR(koleos_imu_raw_to_g_4g(0), 0.0f, 0.0001f);
    CHECK_NEAR(koleos_imu_raw_to_g_4g(8192), 1.0f, 0.0001f);
    CHECK_NEAR(koleos_imu_raw_to_g_4g(-8192), -1.0f, 0.0001f);
    CHECK_NEAR(koleos_imu_raw_to_g_4g(4096), 0.5f, 0.0001f);
    CHECK_NEAR(koleos_imu_raw_to_g(16384, 16384.0f), 1.0f, 0.0001f);
    CHECK_NEAR(koleos_imu_raw_to_g(100, 0.0f), 0.0f, 0.0001f);
}

static void test_imu_tare_and_ema(void)
{
    koleos_imu_filter_t f;
    koleos_imu_filter_init(&f);

    /* Level, stationary 1 g on Z: auto-tare should settle lat/lon near zero. */
    for (int i = 0; i < KOLEOS_IMU_AUTO_TARE_SAMPLES + 4; ++i) {
        koleos_imu_filter_push_g(&f, 0.01f, -0.02f, 0.999f);
    }
    CHECK(f.tared);
    CHECK(f.valid);
    CHECK(fabsf(f.lat_g) < 0.03f);
    CHECK(fabsf(f.lon_g) < 0.03f);

    /* Dashboard tilt: gravity leaks into X/Y until tare. */
    koleos_imu_filter_init(&f);
    for (int i = 0; i < 8; ++i) {
        koleos_imu_filter_push_g(&f, 0.22f, 0.11f, 0.968f);
    }
    CHECK(!f.auto_tare_done || (fabsf(f.lat_g) < 0.05f && fabsf(f.lon_g) < 0.05f));
    koleos_imu_filter_tare(&f);
    koleos_imu_filter_push_g(&f, 0.22f, 0.11f, 0.968f);
    CHECK(f.tared);
    CHECK(fabsf(f.lat_g) < 0.02f);
    CHECK(fabsf(f.lon_g) < 0.02f);

    /* After tare, a 0.40 g lateral step is filtered but tracks the new value. */
    for (int i = 0; i < 20; ++i) {
        koleos_imu_filter_push_g(&f, 0.62f, 0.11f, 0.968f);
    }
    CHECK(f.lat_g > 0.30f);
    CHECK(f.lat_g < 0.45f);

    float ema = 0.0f;
    ema = koleos_imu_ema(ema, 1.0f, 0.25f);
    CHECK_NEAR(ema, 0.25f, 0.0001f);
    ema = koleos_imu_ema(ema, 1.0f, 0.25f);
    CHECK_NEAR(ema, 0.4375f, 0.0001f);
    CHECK_NEAR(koleos_imu_ema(0.5f, 1.0f, 0.0f), 0.5f, 0.0001f);
    CHECK_NEAR(koleos_imu_ema(0.5f, 1.0f, 1.0f), 1.0f, 0.0001f);
}

static void test_imu_peaks_and_clamp(void)
{
    koleos_imu_filter_t f;
    koleos_imu_filter_init(&f);
    koleos_imu_filter_push_vehicle(&f, 0.30f, -0.40f);
    CHECK_NEAR(f.total_g, 0.50f, 0.001f);
    CHECK_NEAR(f.peak_lat_g, 0.30f, 0.001f);
    CHECK_NEAR(f.peak_lon_g, 0.40f, 0.001f);
    CHECK_NEAR(f.peak_total_g, 0.50f, 0.001f);

    for (int i = 0; i < 24; ++i) {
        koleos_imu_filter_push_vehicle(&f, -0.80f, 0.10f);
    }
    CHECK(f.peak_lat_g >= 0.75f);
    CHECK_NEAR(f.peak_lon_g, 0.40f, 0.02f);
    CHECK(f.peak_total_g >= 0.75f);

    float held_lat = f.peak_lat_g;
    float held_tot = f.peak_total_g;
    koleos_imu_filter_push_vehicle(&f, 0.05f, 0.05f);
    CHECK_NEAR(f.peak_lat_g, held_lat, 0.001f);
    CHECK_NEAR(f.peak_total_g, held_tot, 0.001f);

    koleos_imu_filter_reset_peaks(&f);
    CHECK_NEAR(f.peak_lat_g, 0.0f, 0.0001f);
    CHECK_NEAR(f.peak_lon_g, 0.0f, 0.0001f);
    CHECK_NEAR(f.peak_total_g, 0.0f, 0.0001f);

    float clat = 0.0f, clon = 0.0f;
    koleos_imu_clamp_g(0.40f, -0.20f, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 0.40f, 0.0001f);
    CHECK_NEAR(clon, -0.20f, 0.0001f);

    koleos_imu_clamp_g(2.0f, 0.0f, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 1.5f, 0.0001f);
    CHECK_NEAR(clon, 0.0f, 0.0001f);

    koleos_imu_clamp_g(1.2f, 1.2f, 1.5f, &clat, &clon);
    CHECK_NEAR(koleos_imu_total_g(clat, clon), 1.5f, 0.001f);
    CHECK(clat > 0.0f && clon > 0.0f);

    koleos_imu_clamp_g(-3.0f, 4.0f, 1.5f, &clat, &clon);
    CHECK_NEAR(koleos_imu_total_g(clat, clon), 1.5f, 0.001f);
    CHECK(clat < 0.0f && clon > 0.0f);

    koleos_imu_clamp_g(NAN, 0.4f, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 0.0f, 0.0001f);
    CHECK_NEAR(clon, 0.4f, 0.0001f);
    koleos_imu_clamp_g(0.2f, NAN, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 0.2f, 0.0001f);
    CHECK_NEAR(clon, 0.0f, 0.0001f);
    koleos_imu_clamp_g(INFINITY, -INFINITY, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 0.0f, 0.0001f);
    CHECK_NEAR(clon, 0.0f, 0.0001f);
    koleos_imu_clamp_g(-INFINITY, 0.3f, 1.5f, &clat, &clon);
    CHECK_NEAR(clat, 0.0f, 0.0001f);
    CHECK_NEAR(clon, 0.3f, 0.0001f);
}

static void test_imu_attitude_calibration(void)
{
    koleos_imu_att_cal_t cal;
    koleos_imu_att_cal_init(&cal);
    CHECK(!cal.calibrated);

    float roll = 0.0f, pitch = 0.0f;
    koleos_imu_att_cal_apply(&cal, 0.0f, 0.0f, 1.0f, &roll, &pitch);
    CHECK_NEAR(roll, 0.0f, 0.01f);
    CHECK_NEAR(pitch, 0.0f, 0.01f);

    /* Reject zero, out-of-range, and non-finite calibration inputs */
    CHECK(!koleos_imu_att_cal_set(&cal, 0.0f, 0.0f, 0.0f));
    CHECK(!koleos_imu_att_cal_set(&cal, 0.0f, 0.0f, 2.0f));
    CHECK(!koleos_imu_att_cal_set(&cal, NAN, 0.0f, 1.0f));
    CHECK(!cal.calibrated);

    /* Mount tilted 28 deg backward (raw pitch ~ +28 deg) and 5 deg sideways */
    const float rad28 = 28.0f * (3.14159265f / 180.0f);
    const float rad5 = 5.0f * (3.14159265f / 180.0f);
    float mx = -sinf(rad28);
    float my = sinf(rad5) * cosf(rad28);
    float mz = cosf(rad5) * cosf(rad28);

    koleos_imu_att_cal_apply(&cal, mx, my, mz, &roll, &pitch);
    CHECK_NEAR(pitch, 28.0f, 0.1f);
    CHECK(fabsf(roll) > 4.5f);

    CHECK(koleos_imu_att_cal_set(&cal, mx, my, mz));
    CHECK(cal.calibrated);
    koleos_imu_att_cal_apply(&cal, mx, my, mz, &roll, &pitch);
    CHECK_NEAR(roll, 0.0f, 0.05f);
    CHECK_NEAR(pitch, 0.0f, 0.05f);

    /* Pure +10 deg vehicle pitch delta on a 30 deg tilted dashboard mount */
    const float rad30 = 30.0f * (3.14159265f / 180.0f);
    const float rad40 = 40.0f * (3.14159265f / 180.0f);
    CHECK(koleos_imu_att_cal_set(&cal, -sinf(rad30), 0.0f, cosf(rad30)));
    koleos_imu_att_cal_apply(&cal, -sinf(rad40), 0.0f, cosf(rad40), &roll, &pitch);
    CHECK_NEAR(roll, 0.0f, 0.05f);
    CHECK_NEAR(pitch, 10.0f, 0.1f);

    /* Inverted 180 deg edge case: must remain finite and calibrated to 0/0 */
    CHECK(koleos_imu_att_cal_set(&cal, 0.0f, 0.0f, -1.0f));
    koleos_imu_att_cal_apply(&cal, 0.0f, 0.0f, -1.0f, &roll, &pitch);
    CHECK_NEAR(roll, 0.0f, 0.05f);
    CHECK_NEAR(pitch, 0.0f, 0.05f);
}

static void test_imu_demo_trajectory(void)
{
    float lat0 = 0.0f, lon0 = 0.0f, lat1 = 0.0f, lon1 = 0.0f;
    koleos_imu_demo_g(0, &lat0, &lon0);
    koleos_imu_demo_g(2500, &lat1, &lon1);
    CHECK(fabsf(lat1 - lat0) > 0.05f || fabsf(lon1 - lon0) > 0.05f);

    float peak = 0.0f;
    bool saw_lat = false;
    bool saw_lon = false;
    for (uint32_t t = 0; t < 20000; t += 100) {
        float lat = 0.0f, lon = 0.0f;
        koleos_imu_demo_g(t, &lat, &lon);
        float tot = koleos_imu_total_g(lat, lon);
        if (tot > peak) {
            peak = tot;
        }
        if (fabsf(lat) > 0.25f) {
            saw_lat = true;
        }
        if (fabsf(lon) > 0.20f) {
            saw_lon = true;
        }
        CHECK(tot < 1.8f);
    }
    CHECK(saw_lat);
    CHECK(saw_lon);
    CHECK(peak > 0.70f);

    vehicle_telemetry_t telem;
    vehicle_telemetry_init(&telem);
    koleos_demo_fill(&telem, 4000);
    float peak_before = telem.peak_total_g;
    CHECK(peak_before > 0.0f);
    koleos_demo_reset_peaks();
    /* Reset is deferred until the next fill consumes the atomic request. */
    CHECK_NEAR(telem.peak_total_g, peak_before, 0.0001f);
    koleos_demo_fill(&telem, 4030);
    CHECK_NEAR(telem.peak_total_g, telem.total_g, 0.001f);
    CHECK(telem.imu_valid);
}

static void test_demo_peak_reset_request(void)
{
    vehicle_telemetry_t telem;
    vehicle_telemetry_init(&telem);
    for (uint32_t t = 0; t < 3000; t += 30) {
        koleos_demo_fill(&telem, t);
    }
    float held = telem.peak_total_g;
    CHECK(held > 0.2f);

    koleos_demo_reset_peaks();
    koleos_demo_reset_peaks(); /* second request stays latched until fill */
    koleos_demo_fill(&telem, 3030);
    CHECK(telem.peak_total_g <= telem.total_g + 0.001f);
    CHECK(telem.peak_total_g < held);

    float after = telem.peak_total_g;
    koleos_demo_fill(&telem, 3060);
    CHECK(telem.peak_total_g + 0.0001f >= after);
}

static void test_ota_logic(void)
{
    CHECK(koleos_ota_ssid_valid("Koleos-OBD-OTA"));
    CHECK(koleos_ota_ssid_valid("A"));
    CHECK(!koleos_ota_ssid_valid(""));
    CHECK(!koleos_ota_ssid_valid(NULL));
    CHECK(!koleos_ota_ssid_valid("bad\nssid"));
    CHECK(!koleos_ota_ssid_valid("012345678901234567890123456789012")); /* 33 chars */

    CHECK(koleos_ota_sta_password_valid(""));
    CHECK(koleos_ota_sta_password_valid("12345678"));
    CHECK(!koleos_ota_sta_password_valid("short"));
    CHECK(!koleos_ota_sta_password_valid(NULL));
    CHECK(koleos_ota_ap_password_wpa2("12345678"));
    CHECK(!koleos_ota_ap_password_wpa2("1234567"));
    CHECK(!koleos_ota_ap_password_wpa2(""));

    CHECK(koleos_ota_url_valid("http://192.168.4.2:8000/koleos_obd_gauge.bin"));
    CHECK(koleos_ota_url_valid("https://example.com/fw.bin"));
    CHECK(koleos_ota_url_valid(
        "https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin"));
    CHECK(koleos_ota_url_is_https(
        "https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin"));
    CHECK(koleos_ota_url_is_https("https://example.com/fw.bin"));
    CHECK(!koleos_ota_url_is_https("http://example.com/fw.bin"));
    CHECK(!koleos_ota_url_valid(""));
    CHECK(!koleos_ota_url_valid(NULL));
    CHECK(!koleos_ota_url_valid("ftp://example.com/fw.bin"));
    CHECK(!koleos_ota_url_valid("http://"));
    CHECK(!koleos_ota_url_valid("https:// bad.com/fw.bin"));
    CHECK(!koleos_ota_url_valid("javascript:alert(1)"));
    CHECK(KOLEOS_OTA_URL_MAX >= 256);
    {
        char url_256[KOLEOS_OTA_URL_MAX + 1];
        char url_257[KOLEOS_OTA_URL_MAX + 2];
        const char *prefix = "https://example.com/";
        size_t prefix_len = strlen(prefix);
        memset(url_256, 'a', sizeof(url_256));
        memcpy(url_256, prefix, prefix_len);
        url_256[KOLEOS_OTA_URL_MAX] = '\0';
        CHECK(strlen(url_256) == 256);
        CHECK(koleos_ota_url_valid(url_256));
        memset(url_257, 'b', sizeof(url_257));
        memcpy(url_257, prefix, prefix_len);
        url_257[KOLEOS_OTA_URL_MAX + 1] = '\0';
        CHECK(strlen(url_257) == 257);
        CHECK(!koleos_ota_url_valid(url_257));
    }

    CHECK(koleos_ota_clamp_progress(-4) == 0);
    CHECK(koleos_ota_clamp_progress(0) == 0);
    CHECK(koleos_ota_clamp_progress(55) == 55);
    CHECK(koleos_ota_clamp_progress(100) == 100);
    CHECK(koleos_ota_clamp_progress(140) == 100);
    CHECK(koleos_ota_progress_pct(0, 1000) == 0);
    CHECK(koleos_ota_progress_pct(250, 1000) == 25);
    CHECK(koleos_ota_progress_pct(1000, 1000) == 100);
    CHECK(koleos_ota_progress_pct(1500, 1000) == 100);
    CHECK(koleos_ota_progress_pct(10, 0) == 0);
    CHECK(koleos_ota_progress_pct(-1, 100) == 0);

    CHECK(!koleos_ota_state_inhibits_sleep(KOLEOS_OTA_IDLE));
    CHECK(koleos_ota_state_inhibits_sleep(KOLEOS_OTA_AP_READY));
    CHECK(koleos_ota_state_inhibits_sleep(KOLEOS_OTA_CONNECTING));
    CHECK(koleos_ota_state_inhibits_sleep(KOLEOS_OTA_DOWNLOADING));
    CHECK(koleos_ota_state_inhibits_sleep(KOLEOS_OTA_FLASHING));
    CHECK(koleos_ota_state_inhibits_sleep(KOLEOS_OTA_REBOOTING));
    CHECK(!koleos_ota_state_inhibits_sleep(KOLEOS_OTA_ERROR));
    CHECK(!koleos_ota_state_inhibits_sleep(KOLEOS_OTA_DONE));

    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_IDLE, KOLEOS_OTA_STARTING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_STARTING, KOLEOS_OTA_AP_READY));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_STARTING, KOLEOS_OTA_CONNECTING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_AP_READY, KOLEOS_OTA_FLASHING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_CONNECTING, KOLEOS_OTA_DOWNLOADING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_DOWNLOADING, KOLEOS_OTA_FLASHING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_FLASHING, KOLEOS_OTA_REBOOTING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_AP_READY, KOLEOS_OTA_IDLE));
    CHECK(!koleos_ota_transition_ok(KOLEOS_OTA_FLASHING, KOLEOS_OTA_IDLE));
    CHECK(!koleos_ota_transition_ok(KOLEOS_OTA_IDLE, KOLEOS_OTA_FLASHING));
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_CONNECTING, KOLEOS_OTA_ERROR));

    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_IDLE), "IDLE") == 0);
    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_AP_READY), "AP READY") == 0);
    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_CONNECTING), "CONNECTING") == 0);
    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_FLASHING), "FLASHING") == 0);
    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_DONE), "DONE") == 0);
    CHECK(strcmp(koleos_ota_state_label(KOLEOS_OTA_ERROR), "ERROR") == 0);

    CHECK(!koleos_ota_config_ready_for_url("", "http://192.168.1.2/fw.bin"));
    CHECK(!koleos_ota_config_ready_for_url("shop", ""));
    CHECK(koleos_ota_config_ready_for_url("shop", "http://192.168.1.2/fw.bin"));
    CHECK(koleos_ota_config_ready_for_url(
        "shop",
        "https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin"));

    /* Built-in mirrors & source selection */
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_EO_COM));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_HK_COM));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_MONLOR));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_J8));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_CDN_ORG));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_WGETLA));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_NXNOW));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_FASTGIT));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_DPIK));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_EDGEONE));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_GHORG));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_GHFAST));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_GHPROXY));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_GHNET));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_HKGH));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_AKAMS));
    CHECK(koleos_ota_url_valid(KOLEOS_OTA_URL_GITHUB));
    CHECK(koleos_ota_source_valid(KOLEOS_OTA_SRC_AUTO));
    CHECK(koleos_ota_source_valid(KOLEOS_OTA_SRC_DPIK));
    CHECK(!koleos_ota_source_valid(-1));
    CHECK(!koleos_ota_source_valid(KOLEOS_OTA_SRC_COUNT));
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_AUTO) == KOLEOS_OTA_SRC_GHFAST);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_GHFAST) == KOLEOS_OTA_SRC_GHPROXY);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_GHPROXY) == KOLEOS_OTA_SRC_GITHUB);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_GITHUB) == KOLEOS_OTA_SRC_CUSTOM);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_CUSTOM) == KOLEOS_OTA_SRC_EDGEONE);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_EDGEONE) == KOLEOS_OTA_SRC_GHORG);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_GHORG) == KOLEOS_OTA_SRC_GHNET);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_GHNET) == KOLEOS_OTA_SRC_HKGH);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_HKGH) == KOLEOS_OTA_SRC_AKAMS);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_AKAMS) == KOLEOS_OTA_SRC_EO_COM);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_EO_COM) == KOLEOS_OTA_SRC_HK_COM);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_HK_COM) == KOLEOS_OTA_SRC_MONLOR);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_MONLOR) == KOLEOS_OTA_SRC_J8);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_J8) == KOLEOS_OTA_SRC_CDN_ORG);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_CDN_ORG) == KOLEOS_OTA_SRC_WGETLA);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_WGETLA) == KOLEOS_OTA_SRC_NXNOW);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_NXNOW) == KOLEOS_OTA_SRC_FASTGIT);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_FASTGIT) == KOLEOS_OTA_SRC_DPIK);
    CHECK(koleos_ota_source_next(KOLEOS_OTA_SRC_DPIK) == KOLEOS_OTA_SRC_AUTO);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_AUTO), "AUTO") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_GHFAST), "GHFAST") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_GHPROXY), "GHPROXY") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_GITHUB), "GITHUB") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_CUSTOM), "CUSTOM") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_EDGEONE), "EDGEONE") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_GHORG), "GH-ORG") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_GHNET), "GH-NET") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_HKGH), "HK-PROXY") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_AKAMS), "AKAMS") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_EO_COM), "EO-COM") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_HK_COM), "HK-COM") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_MONLOR), "MONLOR") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_J8), "GH-J8") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_CDN_ORG), "CDN-ORG") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_WGETLA), "WGET-LA") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_NXNOW), "NXNOW") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_FASTGIT), "FASTGIT") == 0);
    CHECK(strcmp(koleos_ota_source_label(KOLEOS_OTA_SRC_DPIK), "DPIK") == 0);
    CHECK(koleos_ota_transition_ok(KOLEOS_OTA_FLASHING, KOLEOS_OTA_DOWNLOADING));

    {
        char host[32];
        const char *cands[KOLEOS_OTA_CANDIDATES_MAX];
        size_t n;

        koleos_ota_url_host(KOLEOS_OTA_URL_EO_COM, host, sizeof(host));
        CHECK(strcmp(host, "edgeone.gh-proxy.com") == 0);
        koleos_ota_url_host(KOLEOS_OTA_URL_MONLOR, host, sizeof(host));
        CHECK(strcmp(host, "gh.monlor.com") == 0);
        koleos_ota_url_host(KOLEOS_OTA_URL_WGETLA, host, sizeof(host));
        CHECK(strcmp(host, "wget.la") == 0);
        koleos_ota_url_host("http://192.168.1.50:8000/fw.bin", host, sizeof(host));
        CHECK(strcmp(host, "192.168.1.50:8000") == 0);

        /* AUTO with default URL: 16 mirrors first, then GitHub direct (17 unique) */
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_AUTO, KOLEOS_OTA_URL_GITHUB,
                                        KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 17);
        CHECK(strcmp(cands[0], KOLEOS_OTA_URL_EO_COM) == 0);
        CHECK(strcmp(cands[1], KOLEOS_OTA_URL_HK_COM) == 0);
        CHECK(strcmp(cands[2], KOLEOS_OTA_URL_MONLOR) == 0);
        CHECK(strcmp(cands[3], KOLEOS_OTA_URL_J8) == 0);
        CHECK(strcmp(cands[4], KOLEOS_OTA_URL_GHPROXY) == 0);
        CHECK(strcmp(cands[15], KOLEOS_OTA_URL_AKAMS) == 0);
        CHECK(strcmp(cands[16], KOLEOS_OTA_URL_GITHUB) == 0);

        /* AUTO with distinct custom URL: custom first, then 16 mirrors, then GitHub (18 unique) */
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_AUTO, "http://192.168.1.50:8000/fw.bin",
                                        KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 18);
        CHECK(strcmp(cands[0], "http://192.168.1.50:8000/fw.bin") == 0);
        CHECK(strcmp(cands[1], KOLEOS_OTA_URL_EO_COM) == 0);
        CHECK(strcmp(cands[17], KOLEOS_OTA_URL_GITHUB) == 0);

        /* AUTO deduplicates when custom URL matches one of the built-in mirrors */
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_AUTO, KOLEOS_OTA_URL_MONLOR,
                                        KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 17);
        CHECK(strcmp(cands[0], KOLEOS_OTA_URL_EO_COM) == 0);

        /* Manual single-source modes return exactly 1 URL */
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_EO_COM, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_EO_COM) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_HK_COM, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_HK_COM) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_MONLOR, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_MONLOR) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_J8, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_J8) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_CDN_ORG, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_CDN_ORG) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_WGETLA, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_WGETLA) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_NXNOW, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_NXNOW) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_FASTGIT, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_FASTGIT) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_DPIK, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_DPIK) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_EDGEONE, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_EDGEONE) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_GHORG, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GHORG) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_GHFAST, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GHFAST) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_GHPROXY, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GHPROXY) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_GHNET, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GHNET) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_HKGH, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_HKGH) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_AKAMS, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_AKAMS) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_GITHUB, "", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GITHUB) == 0);
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_CUSTOM, "http://192.168.1.50:8000/fw.bin",
                                        KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], "http://192.168.1.50:8000/fw.bin") == 0);
        /* Invalid custom falls back to GitHub */
        n = koleos_ota_build_candidates(KOLEOS_OTA_SRC_CUSTOM, "bad", KOLEOS_OTA_URL_GITHUB, cands);
        CHECK(n == 1 && strcmp(cands[0], KOLEOS_OTA_URL_GITHUB) == 0);
        CHECK(koleos_ota_build_candidates(KOLEOS_OTA_SRC_AUTO, "", "", NULL) == 0);
    }
}

static void test_ota_scan_helpers(void)
{
    char esc[64];
    char json[512];
    char tiny[4];
    koleos_ota_scan_ap_t aps[8];
    size_t n;

    CHECK(koleos_ota_json_escape("plain", esc, sizeof(esc)));
    CHECK(strcmp(esc, "plain") == 0);
    CHECK(koleos_ota_json_escape("a\"b\\c", esc, sizeof(esc)));
    CHECK(strcmp(esc, "a\\\"b\\\\c") == 0);
    CHECK(koleos_ota_json_escape("x\ny\tz", esc, sizeof(esc)));
    CHECK(strcmp(esc, "x\\u000ay\\u0009z") == 0);
    CHECK(koleos_ota_json_escape("", esc, sizeof(esc)));
    CHECK(esc[0] == '\0');
    CHECK(!koleos_ota_json_escape(NULL, esc, sizeof(esc)));
    CHECK(!koleos_ota_json_escape("abcd", tiny, sizeof(tiny)));
    CHECK(tiny[0] == '\0');
    CHECK(!koleos_ota_json_escape("\"", tiny, 2));

    memset(aps, 0, sizeof(aps));
    copy_trunc_test(aps[0].ssid, sizeof(aps[0].ssid), "Home");
    aps[0].rssi = -70;
    aps[0].auth = true;
    copy_trunc_test(aps[1].ssid, sizeof(aps[1].ssid), "");
    aps[1].rssi = -20;
    copy_trunc_test(aps[2].ssid, sizeof(aps[2].ssid), "Home");
    aps[2].rssi = -40;
    aps[2].auth = true;
    copy_trunc_test(aps[3].ssid, sizeof(aps[3].ssid), "Cafe");
    aps[3].rssi = -55;
    aps[3].auth = false;
    copy_trunc_test(aps[4].ssid, sizeof(aps[4].ssid), "Home");
    aps[4].rssi = -80;
    aps[4].auth = false;
    n = koleos_ota_scan_normalize(aps, 5, KOLEOS_OTA_SCAN_KEEP_MAX);
    CHECK(n == 2);
    CHECK(strcmp(aps[0].ssid, "Home") == 0);
    CHECK(aps[0].rssi == -40);
    CHECK(aps[0].auth);
    CHECK(strcmp(aps[1].ssid, "Cafe") == 0);
    CHECK(aps[1].rssi == -55);
    CHECK(!aps[1].auth);
    CHECK(koleos_ota_scan_normalize(NULL, 3, 20) == 0);
    CHECK(koleos_ota_scan_normalize(aps, 0, 20) == 0);

    memset(aps, 0, sizeof(aps));
    for (int i = 0; i < 8; ++i) {
        aps[i].ssid[0] = (char)('A' + i);
        aps[i].ssid[1] = '\0';
        aps[i].rssi = -10 * i;
        aps[i].auth = (i % 2) == 0;
    }
    n = koleos_ota_scan_normalize(aps, 8, 3);
    CHECK(n == 3);
    CHECK(aps[0].ssid[0] == 'A' && aps[0].rssi == 0);
    CHECK(aps[1].ssid[0] == 'B' && aps[1].rssi == -10);
    CHECK(aps[2].ssid[0] == 'C' && aps[2].rssi == -20);

    CHECK(koleos_ota_scan_json(aps, n, json, sizeof(json)));
    CHECK(strcmp(json,
                 "[{\"ssid\":\"A\",\"rssi\":0,\"auth\":true},"
                 "{\"ssid\":\"B\",\"rssi\":-10,\"auth\":false},"
                 "{\"ssid\":\"C\",\"rssi\":-20,\"auth\":true}]") == 0);
    CHECK(koleos_ota_scan_json(NULL, 0, json, sizeof(json)));
    CHECK(strcmp(json, "[]") == 0);
    copy_trunc_test(aps[0].ssid, sizeof(aps[0].ssid), "Q\"\\");
    aps[0].rssi = -33;
    aps[0].auth = true;
    CHECK(koleos_ota_scan_json(aps, 1, json, sizeof(json)));
    CHECK(strcmp(json, "[{\"ssid\":\"Q\\\"\\\\\",\"rssi\":-33,\"auth\":true}]") == 0);
    CHECK(!koleos_ota_scan_json(aps, 1, tiny, sizeof(tiny)));
    CHECK(!koleos_ota_scan_json(aps, 1, NULL, 16));
}

static void test_axp2101_decode_and_format(void)
{
    axp2101_battery_t b;
    char buf[40];

    /* Present, discharging, 85%. STATUS1 bit3=present, bit5=vbus; STATUS2 bits6:5=10. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 85, true, &b);
    CHECK(b.valid);
    CHECK(b.bat_present);
    CHECK(b.vbus_good);
    CHECK(b.chg_status == AXP2101_CHG_DISCHARGING);
    CHECK(b.percent == 85);
    CHECK(!axp2101_is_charging(&b));
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_HIGH);
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "85%") == 0);
    axp2101_format_p3_dev(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "DEV 85%") == 0);
    axp2101_format_p1_footer(true, 14.0f, true, 48210, &b, buf, sizeof(buf));
    CHECK(strcmp(buf, "14.0V | 48210 km | 85%") == 0);

    /* Charging uses 85%+ on the footer and DEV 85% CHG on P3. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 85, true, &b);
    CHECK(b.valid);
    CHECK(axp2101_is_charging(&b));
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_CHARGING);
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "85%+") == 0);
    axp2101_format_p3_dev(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "DEV 85% CHG") == 0);

    /* Standby / full is not marked charging. */
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_STANDBY << 5), 100, true, &b);
    CHECK(b.valid);
    CHECK(!b.vbus_good);
    CHECK(b.chg_status == AXP2101_CHG_STANDBY);
    CHECK(!axp2101_is_charging(&b));
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "100%") == 0);

    /* Absent battery is invalid even if the gauge reports 0%. */
    axp2101_decode_battery(0x20, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 0, true, &b);
    CHECK(!b.valid);
    CHECK(!b.bat_present);
    CHECK(b.vbus_good);
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "--%") == 0);
    axp2101_format_p3_dev(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "DEV --%") == 0);
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_UNKNOWN);

    /* I2C failure is invalid. */
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_CHARGING << 5), 50, false, &b);
    CHECK(!b.valid);
    axp2101_format_p1_footer(false, 0.0f, false, 0, &b, buf, sizeof(buf));
    CHECK(strcmp(buf, "--.-V | -- km | --%") == 0);

    /* Percent > 100 is rejected, never clamped into a fake 100%. */
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 101, true, &b);
    CHECK(!b.valid);
    CHECK(b.bat_present);
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "--%") == 0);
    axp2101_decode_battery(0x08, 0, 255, true, &b);
    CHECK(!b.valid);

    /* Charge-level bands. */
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 19, true, &b);
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_LOW);
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 20, true, &b);
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_MID);
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 35, true, &b);
    CHECK(axp2101_display_level(&b) == AXP2101_LEVEL_HIGH);
    axp2101_decode_battery(0x08, (uint8_t)(AXP2101_CHG_DISCHARGING << 5), 0, true, &b);
    CHECK(b.valid);
    CHECK(b.percent == 0);
    axp2101_format_footer_pct(&b, buf, sizeof(buf));
    CHECK(strcmp(buf, "0%") == 0);

    /* Max-length footer stays concise. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 100, true, &b);
    axp2101_format_p1_footer(true, 14.4f, true, 199999, &b, buf, sizeof(buf));
    CHECK(strcmp(buf, "14.4V | 199999 km | 100%+") == 0);
    CHECK(strlen(buf) <= 26);
}

static void test_axp2101_power_policy(void)
{
    axp2101_battery_t b;

    /* Engine running: always allow charging regardless of battery presence, level, or prev policy. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 100, true, &b);
    CHECK(axp2101_choose_power_policy(&b, false, AXP2101_PWR_ALLOW_CHARGE) == AXP2101_PWR_ALLOW_CHARGE);
    CHECK(axp2101_choose_power_policy(&b, false, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_ALLOW_CHARGE);
    CHECK(axp2101_policy_allows_charging(AXP2101_PWR_ALLOW_CHARGE));
    CHECK(axp2101_choose_power_policy(NULL, false, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_ALLOW_CHARGE);

    /* Engine off with healthy battery (>= 20% and not in low-bat charge cycle): prefer battery. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 85, true, &b);
    CHECK(axp2101_choose_power_policy(&b, true, AXP2101_PWR_ALLOW_CHARGE) == AXP2101_PWR_PREFER_BATTERY);
    CHECK(!axp2101_policy_allows_charging(AXP2101_PWR_PREFER_BATTERY));
    CHECK(strcmp(axp2101_power_policy_label(AXP2101_PWR_PREFER_BATTERY),
                 "BAT-FIRST (CHG PAUSED)") == 0);

    /* Parked starting at 20% (not previously charging for low bat): prefer battery. */
    axp2101_decode_battery(0x08 | 0x20, 0, 20, true, &b);
    CHECK(axp2101_choose_power_policy(&b, true, AXP2101_PWR_ALLOW_CHARGE) == AXP2101_PWR_PREFER_BATTERY);

    /* Drops below 20% -> enters low-battery charging mode. */
    axp2101_decode_battery(0x08 | 0x20, 0, 19, true, &b);
    axp2101_power_policy_t pol = axp2101_choose_power_policy(&b, true, AXP2101_PWR_PREFER_BATTERY);
    CHECK(pol == AXP2101_PWR_FALLBACK_LOW_BAT);
    CHECK(axp2101_policy_allows_charging(pol));
    CHECK(strcmp(axp2101_power_policy_label(AXP2101_PWR_FALLBACK_LOW_BAT),
                 "CHG: LOW BAT (<20% -> >50%)") == 0);

    /* Hysteresis rising band: 20%, 35%, 50% stay charging until > 50%. */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 20, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_FALLBACK_LOW_BAT);
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 35, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_FALLBACK_LOW_BAT);
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 50, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_FALLBACK_LOW_BAT);

    /* Reaches 51% (> 50%) -> stops charging (PREFER_BATTERY). */
    axp2101_decode_battery(0x08 | 0x20, (uint8_t)(AXP2101_CHG_CHARGING << 5), 51, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_PREFER_BATTERY);
    CHECK(!axp2101_policy_allows_charging(pol));

    /* Hysteresis falling band: 50%, 35%, 20% stay paused until < 20%. */
    axp2101_decode_battery(0x08 | 0x20, 0, 50, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_PREFER_BATTERY);
    axp2101_decode_battery(0x08 | 0x20, 0, 35, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_PREFER_BATTERY);
    axp2101_decode_battery(0x08 | 0x20, 0, 20, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_PREFER_BATTERY);

    /* Falls to 19% again -> resumes charging. */
    axp2101_decode_battery(0x08 | 0x20, 0, 19, true, &b);
    pol = axp2101_choose_power_policy(&b, true, pol);
    CHECK(pol == AXP2101_PWR_FALLBACK_LOW_BAT);

    /* Engine starts while in PREFER_BATTERY or FALLBACK_LOW_BAT -> unrestricted ALLOW_CHARGE. */
    axp2101_decode_battery(0x08 | 0x20, 0, 80, true, &b);
    CHECK(axp2101_choose_power_policy(&b, false, pol) == AXP2101_PWR_ALLOW_CHARGE);

    /* Engine off with missing battery, invalid percent, I2C failure, or NULL: fallback. */
    axp2101_decode_battery(0x20, 0, 90, true, &b);
    CHECK(axp2101_choose_power_policy(&b, true, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_FALLBACK_NO_BAT);
    CHECK(axp2101_policy_allows_charging(AXP2101_PWR_FALLBACK_NO_BAT));
    axp2101_decode_battery(0x08 | 0x20, 0, 101, true, &b);
    CHECK(axp2101_choose_power_policy(&b, true, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_FALLBACK_NO_BAT);
    axp2101_decode_battery(0x08 | 0x20, 0, 80, false, &b);
    CHECK(axp2101_choose_power_policy(&b, true, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_FALLBACK_NO_BAT);
    CHECK(axp2101_choose_power_policy(NULL, true, AXP2101_PWR_PREFER_BATTERY) == AXP2101_PWR_FALLBACK_NO_BAT);

    /* Ensure register bit definitions match datasheet (0x18 bit 1 = charge en, bit 3 = gauge). */
    CHECK(AXP2101_CELL_BAT_CHG_EN == 0x02u);
    CHECK(AXP2101_GAUGE_ENABLE == 0x08u);
    CHECK((AXP2101_CELL_BAT_CHG_EN & AXP2101_GAUGE_ENABLE) == 0u);
    CHECK(AXP2101_PREFER_BAT_MIN_PCT == 20u);
    CHECK(AXP2101_CHG_STOP_PCT == 50u);
}

static void test_theme_and_brightness_decoders(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    CHECK(!t.cluster_skin_valid);
    CHECK(t.cluster_skin == KOLEOS_SKIN_NORMAL);
    CHECK(!t.ambi_color_valid);
    CHECK(!t.dimmer_pct.valid);
    CHECK(!t.day_night_valid);

    rx(&t, 10000);

    /* 0x02BE CLUSTER_R4: raw=0 -> DYNAMIC (S4, swapped with S1) at d[0] bits 0..1 => 0x00,
     * dimmer raw=15 (75%) at d[1] bits 0..5 => 15 << 2 = 0x3C. */
    uint8_t r4_dyn[] = {0x00, 0x3C, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, r4_dyn, 3));
    CHECK(t.cluster_skin_valid);
    CHECK(t.cluster_skin == KOLEOS_SKIN_DYNAMIC);
    CHECK(t.dimmer_pct.valid);
    CHECK_NEAR(t.dimmer_pct.value, 75.0f, 0.01f);

    /* Short frame rejected. */
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, r4_dyn, 1));

    /* Raw dimmer > 20 clamps cleanly to 100%. raw=3 -> ECO (S1, swapped with S4). */
    uint8_t r4_clamp[] = {0xC0, 0xFC, 0x00}; /* raw 63 -> clamp 100% */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, r4_clamp, 3));
    CHECK(t.cluster_skin == KOLEOS_SKIN_ECO);
    CHECK_NEAR(t.dimmer_pct.value, 100.0f, 0.01f);

    /* 0x0503 UserSetPref_R2 while 0x02BE is fresh: status beats request. */
    uint8_t pref[] = {0x20, 0, 0, 0, 0, 0x08, 0}; /* skinReq=2 (COMFORT), dimReq=8 (40%) */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_USER_PREF_R2, pref, 7));
    CHECK(t.cluster_skin == KOLEOS_SKIN_ECO);
    CHECK_NEAR(t.dimmer_pct.value, 100.0f, 0.01f);

    /* After passive hold expires, 0x0503 request takes effect. */
    rx(&t, 10000 + KOLEOS_PASSIVE_HOLD_US + 1);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_USER_PREF_R2, pref, 7));
    CHECK(t.cluster_skin == KOLEOS_SKIN_COMFORT);
    CHECK_NEAR(t.dimmer_pct.value, 40.0f, 0.01f);

    /* skinReq=0 (No request) leaves existing skin untouched; dimReq=30 clamps to 100%. */
    uint8_t pref_noreq[] = {0x00, 0, 0, 0, 0, 0x1E, 0};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_USER_PREF_R2, pref_noreq, 7));
    CHECK(t.cluster_skin == KOLEOS_SKIN_COMFORT);
    CHECK_NEAR(t.dimmer_pct.value, 100.0f, 0.01f);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_USER_PREF_R2, pref, 5));

    /* 0x0529 MM_MMI_R1: AmbiLightColorStatus (i=3, bo=1, bc=4) + Intensity (i=3, bo=5, bc=5).
     * color=5 (0b0101 -> bits 1..4 of d[3] => 0x28), intensity=14 (70% -> 0b01110 => d[3]|=0x03, d[4]=0x80). */
    uint8_t mmi[] = {0, 0, 0, 0x2B, 0x80};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, mmi, 5));
    CHECK(t.ambi_color_valid);
    CHECK(t.ambi_color == 5u);
    CHECK(t.ambi_intensity_pct.valid);
    CHECK_NEAR(t.ambi_intensity_pct.value, 70.0f, 0.01f);

    /* color=0 marks ambient color unavailable; intensity raw=25 clamps to 100%. */
    uint8_t mmi_off[] = {0, 0, 0, 0x06, 0x40}; /* color=0, int=0b11001=25 */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, mmi_off, 5));
    CHECK(!t.ambi_color_valid);
    CHECK(t.ambi_color == 0u);
    CHECK_NEAR(t.ambi_intensity_pct.value, 100.0f, 0.01f);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, mmi, 4));

    /* 0x044E CLUSTER_R1: 5-byte legacy fuel frame keeps day_night untouched. */
    uint8_t fuel5[] = {0, 0, 0, 0, 42};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL, fuel5, 5));
    CHECK_NEAR(t.fuel_raw_l.value, 42.0f, 0.01f);
    CHECK(!t.day_night_valid);

    /* 7-byte 0x044E with DayNightStatusForBacklights=1 (d[5] bit 6 => 0x02). */
    uint8_t fuel7_night[] = {0, 0, 0, 0, 40, 0x02, 0};
    uint64_t t_dn = 2000000;
    rx(&t, t_dn);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL, fuel7_night, 7));
    CHECK(t.day_night_valid);
    CHECK(t.is_night);
    CHECK_NEAR(t.fuel_raw_l.value, 40.0f, 0.01f);

    /* 0x0459 BCM_STATUS_R1 DayNightStatusSynth=0 (Day) ignored while 0x044E is fresh. */
    uint8_t bcm_day[] = {0, 0, 0, 0, 0, 0, 0, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_day, 8));
    CHECK(t.is_night);

    /* After hold expires, 0x0459 updates day/night. */
    rx(&t, t_dn + KOLEOS_PASSIVE_HOLD_US + 1);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_day, 8));
    CHECK(!t.is_night);
    uint8_t bcm_night[] = {0, 0, 0, 0, 0, 0, 0, 0x40};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_night, 8));
    CHECK(t.is_night);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_night, 7));

    /* Demo generator emits all 5 Multi-Sense drive modes, skins, colors, day/night, and dimmer. */
    CHECK(KOLEOS_AMBI_COLOR_COUNT == 5u);
    {
        const koleos_drive_mode_t exp_mode[5] = {
            KOLEOS_DRIVE_MODE_ECO, KOLEOS_DRIVE_MODE_COMFORT, KOLEOS_DRIVE_MODE_NEUTRAL,
            KOLEOS_DRIVE_MODE_SPORT, KOLEOS_DRIVE_MODE_PERSO
        };
        const koleos_cluster_skin_t exp_skin[5] = {
            KOLEOS_SKIN_ECO, KOLEOS_SKIN_COMFORT, KOLEOS_SKIN_NORMAL,
            KOLEOS_SKIN_DYNAMIC, KOLEOS_SKIN_NORMAL
        };
        const uint8_t exp_col[5] = {1u, 3u, 5u, 2u, 4u};
        const char *exp_lbl[5] = {"ECO", "COMFORT", "NEUTRAL", "SPORT", "PERSO"};
        for (uint32_t i = 0; i < 5u; ++i) {
            vehicle_telemetry_init(&t);
            koleos_demo_fill(&t, i * 10000u);
            CHECK(t.drive_mode_valid && t.drive_mode == exp_mode[i]);
            CHECK(t.cluster_skin_valid && t.cluster_skin == exp_skin[i]);
            CHECK(t.ambi_color_valid && t.ambi_color == exp_col[i]);
            CHECK(koleos_resolve_p1_skin(&t) == exp_skin[i]);
            CHECK(koleos_resolve_p1_color(&t) == exp_col[i]);
            CHECK(strcmp(koleos_p1_status_label(&t), exp_lbl[i]) == 0);
            CHECK(t.day_night_valid);
            CHECK(t.dimmer_pct.valid);
        }
    }

    /* Drive-mode P1 resolution: 0x45A fallback + explicit 0x2BE/0x503 & 0x529 CAN overrides */
    vehicle_telemetry_init(&t);
    CHECK(koleos_resolve_p1_skin(&t) == KOLEOS_SKIN_COMFORT);
    CHECK(koleos_resolve_p1_color(&t) == 3u);
    CHECK(strcmp(koleos_p1_status_label(&t), "COMFORT") == 0);

    {
        const uint8_t mode_bytes[5] = {0x79, 0x7A, 0x3B, 0xBC, 0x3D};
        const koleos_cluster_skin_t exp_skin[5] = {
            KOLEOS_SKIN_ECO, KOLEOS_SKIN_COMFORT, KOLEOS_SKIN_NORMAL,
            KOLEOS_SKIN_DYNAMIC, KOLEOS_SKIN_NORMAL
        };
        const uint8_t exp_col[5] = {1u, 3u, 5u, 2u, 4u};
        const char *exp_lbl[5] = {"ECO", "COMFORT", "NEUTRAL", "SPORT", "PERSO"};
        for (int i = 0; i < 5; ++i) {
            uint8_t dm[] = {0x00, 0x00, mode_bytes[i], 0x00, 0x00};
            CHECK(koleos_decode_passive(&t, KOLEOS_ID_DRIVE_MODE, dm, 5));
            CHECK(koleos_resolve_p1_skin(&t) == exp_skin[i]);
            CHECK(koleos_resolve_p1_color(&t) == exp_col[i]);
            CHECK(strcmp(koleos_p1_status_label(&t), exp_lbl[i]) == 0);
        }
    }

    /* Skin-only fallback when neither 0x45A nor 0x529 is valid */
    vehicle_telemetry_init(&t);
    rx(&t, 10000);
    {
        uint8_t c2be_dyn[] = {0x00, 0x3C, 0x00}; /* raw=0 -> DYNAMIC (S4) */
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, c2be_dyn, 3));
        CHECK(koleos_resolve_p1_skin(&t) == KOLEOS_SKIN_DYNAMIC);
        CHECK(koleos_resolve_p1_color(&t) == 2u); /* Red */
        CHECK(strcmp(koleos_p1_status_label(&t), "SPORT") == 0);
    }
}

static void test_companion_and_boot(void)
{
    koleos_boot_state_t bs;
    koleos_boot_eval(0, &bs);
    CHECK(bs.active);
    CHECK(bs.ring_pct == 0u);
    CHECK(bs.scale_pct == 68u);
    CHECK(bs.text_opa == 0u);
    CHECK(bs.overlay_opa == 255u);

    koleos_boot_eval(1000, &bs);
    CHECK(bs.active);
    CHECK(bs.ring_pct == 100u);
    CHECK(bs.scale_pct == 100u);
    CHECK(bs.text_opa > 120u);
    CHECK(bs.overlay_opa == 255u);

    koleos_boot_eval(2650, &bs);
    CHECK(bs.active);
    CHECK(bs.overlay_opa > 0u && bs.overlay_opa < 255u);

    koleos_boot_eval(KOLEOS_BOOT_DURATION_MS, &bs);
    CHECK(!bs.active);
    CHECK(bs.overlay_opa == 0u);

    /* Shutdown Nouvel'R fade-out curve checks */
    koleos_shutdown_state_t ss;
    koleos_shutdown_eval(100u, false, &ss);
    CHECK(ss.active);
    CHECK(ss.bg_opa == 0u);
    CHECK(ss.logo_opa == 0u);

    koleos_shutdown_eval(68u, false, &ss); /* p = 0.32 -> hold at full logo brightness */
    CHECK(ss.bg_opa == 255u);
    CHECK(ss.logo_opa == 255u);
    CHECK(ss.scale_pct == 100u);

    koleos_shutdown_eval(20u, false, &ss); /* p = 0.80 -> fading out */
    CHECK(ss.bg_opa == 255u);
    CHECK(ss.logo_opa > 0u && ss.logo_opa < 255u);
    CHECK(ss.scale_pct < 100u);

    koleos_shutdown_eval(0u, true, &ss);
    CHECK(ss.bg_opa == 255u);
    CHECK(ss.logo_opa == 0u);

    /* KBA1 SD card boot animation header validation */
    uint8_t kba_ok[12] = {'K', 'B', 'A', '1', 200, 0, 200, 0, 20, 0, 30, 0};
    koleos_kba_header_t hdr;
    CHECK(koleos_kba_validate_header(kba_ok, sizeof(kba_ok), KOLEOS_BOOT_PSRAM_MAX, &hdr));
    CHECK(hdr.width == 200u && hdr.height == 200u && hdr.fps == 20u && hdr.frame_count == 30u);
    CHECK(hdr.frame_bytes == 80000u && hdr.total_bytes == 2400000u);

    uint8_t kba_bad_magic[12] = {'B', 'A', 'D', '1', 200, 0, 200, 0, 20, 0, 10, 0};
    CHECK(!koleos_kba_validate_header(kba_bad_magic, sizeof(kba_bad_magic), KOLEOS_BOOT_PSRAM_MAX, &hdr));

    uint8_t kba_too_big[12] = {'K', 'B', 'A', '1', 210, 1, 210, 1, 20, 0, 30, 0}; /* 466x466x2x30 > 3.5MB */
    CHECK(!koleos_kba_validate_header(kba_too_big, sizeof(kba_too_big), KOLEOS_BOOT_PSRAM_MAX, &hdr));
    CHECK(!koleos_kba_validate_header(kba_ok, 8, KOLEOS_BOOT_PSRAM_MAX, &hdr));

    /* Companion damped-spring physics & mood state machine */
    koleos_companion_t c;
    koleos_companion_init(&c);
    CHECK(c.mood == KOLEOS_MOOD_CALM);

    /* Stationary for > 3 s becomes SLEEPY */
    for (int i = 0; i < 80; ++i) {
        koleos_companion_step(&c, 0.05f, 0.0f, 0.0f, 0.0f, true);
    }
    CHECK(c.mood == KOLEOS_MOOD_SLEEPY);
    CHECK(strcmp(koleos_mood_label(c.mood), "SLEEPY") == 0);

    /* Hard braking pitches buddy downward and triggers BRAKE mood */
    koleos_companion_step(&c, 0.05f, 0.0f, -0.7f, 40.0f, true);
    CHECK(c.mood == KOLEOS_MOOD_BRAKE);
    CHECK(c.y > 0.0f);

    /* Strong lateral cornering pushes buddy opposite to turn & sloshes liquid */
    for (int i = 0; i < 15; ++i) {
        koleos_companion_step(&c, 0.04f, 0.9f, 0.1f, 60.0f, true);
    }
    CHECK(c.mood == KOLEOS_MOOD_SPORT);
    CHECK(c.x < -0.1f);
    CHECK(c.slosh_deg < -5.0f);

    /* Clamping keeps position bounded under extreme NaN/Inf inputs */
    koleos_companion_step(&c, 0.05f, 99.0f, -99.0f, NAN, true);
    CHECK(isfinite(c.x) && isfinite(c.y) && sqrtf(c.x * c.x + c.y * c.y) <= 0.87f);

    /* Petting Ponyo triggers HAPPY mood, bounce hop, and settles back to CALM */
    koleos_companion_pet(&c);
    CHECK(c.pet_count == 1u && c.mood == KOLEOS_MOOD_HAPPY && c.hop_vel < -1.0f);
    koleos_companion_step(&c, 0.05f, 0.0f, 0.0f, 0.0f, true);
    CHECK(c.mood == KOLEOS_MOOD_HAPPY && c.hop_y < -0.05f);
    CHECK(strcmp(koleos_mood_label(c.mood), "HAPPY!") == 0);

    /* Tapping hydro ball triggers splash impulse */
    koleos_companion_splash(&c);
    CHECK(fabsf(c.slosh_vel) > 50.0f);
}

static void test_daily_driving_stats(void)
{
    koleos_stats_t s;
    koleos_stats_init(&s);
    CHECK(s.count == 0u);

    /* 72 km/h = 20 m/s for 10 seconds -> 200 m, 10 s, 1 trip, max 72.0 km/h */
    uint32_t t = 1000u;
    koleos_stats_tick(&s, t, 20261223u, true, 72.0f, true, 2000.0f);
    for (int i = 0; i < 10; ++i) {
        t += 1000u;
        koleos_stats_tick(&s, t, 20261223u, true, 72.0f, true, 2000.0f);
    }
    const koleos_day_stat_t *today = koleos_stats_today(&s);
    CHECK(today != NULL);
    CHECK(today->ymd == 20261223u);
    CHECK(today->drive_sec == 10u);
    CHECK(today->distance_m >= 199u && today->distance_m <= 201u);
    CHECK(today->max_speed_x10 == 720u);
    CHECK(today->trips == 1u);
    CHECK(fabsf(koleos_stats_avg_kmh(today) - 72.0f) < 1.0f);

    /* Roll over across 8 days -> retains latest 7 days */
    for (uint32_t d = 1u; d <= 8u; ++d) {
        t += 1000u;
        koleos_stats_tick(&s, t, 20261223u + d, true, 36.0f, true, 1500.0f);
    }
    CHECK(s.count == KOLEOS_STATS_DAYS);
    CHECK(s.days[0].ymd == 20261225u);
    CHECK(s.days[6].ymd == 20261231u);

    /* Blob export / import round-trip */
    koleos_stats_blob_t blob;
    koleos_stats_export_blob(&s, &blob);
    koleos_stats_t s2;
    CHECK(koleos_stats_import_blob(&s2, &blob));
    CHECK(s2.count == KOLEOS_STATS_DAYS);
    CHECK(s2.days[6].distance_m == s.days[6].distance_m);

    blob.magic = 0x12345678u;
    CHECK(!koleos_stats_import_blob(&s2, &blob));

    /* Reset today clears only latest day */
    koleos_stats_reset_today(&s, 20261231u);
    CHECK(koleos_stats_today(&s)->distance_m == 0u);
    CHECK(koleos_stats_today(&s)->drive_sec == 0u);
    CHECK(s.sd_dirty);

    /* SD CSV formatting & parsing round-trip */
    {
        koleos_day_stat_t d = {
            .ymd = 20261226u,
            .distance_m = 34520u,
            .drive_sec = 2845u,
            .max_speed_x10 = 1124u,
            .trips = 2u,
        };
        char row_buf[96];
        CHECK(koleos_stats_format_csv_row(&d, row_buf, sizeof(row_buf)));
        CHECK(strcmp(row_buf, "2026-12-26,34.520,2845,43.7,112.4,2\n") == 0);

        koleos_day_stat_t parsed;
        CHECK(koleos_stats_parse_csv_row(row_buf, &parsed));
        CHECK(parsed.ymd == 20261226u);
        CHECK(parsed.distance_m == 34520u);
        CHECK(parsed.drive_sec == 2845u);
        CHECK(parsed.max_speed_x10 == 1124u);
        CHECK(parsed.trips == 2u);

        CHECK(!koleos_stats_parse_csv_row(KOLEOS_STATS_CSV_HEADER, &parsed));
        CHECK(!koleos_stats_parse_csv_row("2026-13-01,1.0,10,1.0,1.0,1\n", &parsed));
        CHECK(!koleos_stats_parse_csv_row("bad,1,2,3,4,5\n", &parsed));
    }

    /* SD CSV upsert preserves older dates (>7 days), merges matching days, handles reset */
    {
        const char *existing_csv =
            "date,distance_km,drive_sec,avg_kmh,max_kmh,trips\n"
            "2025-01-15,12.500,900,50.0,88.0,1\n"
            "2026-12-20,40.000,3600,40.0,100.0,3\n"
            "2026-12-26,10.000,1000,36.0,80.0,1\n"
            "2026-12-27,5.000,500,36.0,70.0,1\n";
        FILE *in_f = tmpfile();
        FILE *out_f = tmpfile();
        CHECK(in_f != NULL && out_f != NULL);
        CHECK(fputs(existing_csv, in_f) != EOF);
        rewind(in_f);

        koleos_stats_t cur;
        koleos_stats_init(&cur);
        cur.count = 2;
        cur.days[0] = (koleos_day_stat_t){ 20261226u, 18250u, 1500u, 950u, 2u };
        cur.days[1] = (koleos_day_stat_t){ 20261228u, 7100u, 600u, 650u, 1u };

        size_t rows = 0;
        CHECK(koleos_stats_merge_csv_stream(&cur, 0u, false, in_f, out_f, &rows));
        CHECK(rows == 5u);
        fclose(in_f);

        rewind(out_f);
        char buf[1024];
        size_t n = fread(buf, 1, sizeof(buf) - 1, out_f);
        buf[n] = '\0';
        const char *expected =
            "date,distance_km,drive_sec,avg_kmh,max_kmh,trips\n"
            "2025-01-15,12.500,900,50.0,88.0,1\n"
            "2026-12-20,40.000,3600,40.0,100.0,3\n"
            "2026-12-26,18.250,1500,43.8,95.0,2\n"
            "2026-12-27,5.000,500,36.0,70.0,1\n"
            "2026-12-28,7.100,600,42.6,65.0,1\n";
        CHECK(strcmp(buf, expected) == 0);

        /* Reset clears 2026-12-28 cleanly while keeping all prior rows */
        rewind(out_f);
        FILE *out2 = tmpfile();
        CHECK(out2 != NULL);
        koleos_stats_reset_today(&cur, 20261228u);
        CHECK(koleos_stats_merge_csv_stream(&cur, 20261228u, true, out_f, out2, &rows));
        CHECK(rows == 4u);
        fclose(out_f);

        /* Boot import restores latest days onto an empty stats struct and marks sd_dirty=false */
        rewind(out2);
        koleos_stats_t restored;
        koleos_stats_init(&restored);
        bool changed = false;
        CHECK(koleos_stats_import_csv_stream(&restored, out2, &changed));
        CHECK(changed);
        CHECK(restored.count == 4u);
        CHECK(restored.days[0].ymd == 20250115u);
        CHECK(restored.days[2].ymd == 20261226u && restored.days[2].distance_m == 18250u);
        CHECK(restored.days[3].ymd == 20261227u && restored.days[3].distance_m == 5000u);
        CHECK(!restored.sd_dirty);

        /* If NVS had newer mileage for 2026-12-27, import detects sd_behind -> sd_dirty */
        rewind(out2);
        koleos_stats_t nvs_ahead;
        koleos_stats_init(&nvs_ahead);
        nvs_ahead.count = 1;
        nvs_ahead.days[0] = (koleos_day_stat_t){ 20261227u, 9000u, 800u, 850u, 2u };
        CHECK(koleos_stats_import_csv_stream(&nvs_ahead, out2, &changed));
        CHECK(nvs_ahead.days[3].distance_m == 9000u);
        CHECK(nvs_ahead.sd_dirty);
        fclose(out2);
    }
}

static void test_ota_time_sync_helpers(void)
{
    koleos_ota_datetime_t dt;

    /* Valid leap day 2024-02-29 & normal dates */
    CHECK(koleos_ota_parse_time_fields("2024", "2", "29", "23", "59", "59", "4", &dt));
    CHECK(dt.year == 2024 && dt.month == 2 && dt.day == 29);
    CHECK(dt.hour == 23 && dt.min == 59 && dt.sec == 59 && dt.dotw == 4);

    /* Non-leap year 2025-02-29 and April 31 rejected */
    CHECK(!koleos_ota_parse_time_fields("2025", "2", "29", "12", "0", "0", "0", &dt));
    CHECK(!koleos_ota_parse_time_fields("2026", "4", "31", "12", "0", "0", "0", &dt));

    /* Optional dotw defaults cleanly to 0; out-of-range dotw rejected */
    CHECK(koleos_ota_parse_time_fields("2026", "12", "23", "0", "5", "9", NULL, &dt));
    CHECK(dt.dotw == 0);
    CHECK(!koleos_ota_parse_time_fields("2026", "12", "23", "0", "5", "9", "7", &dt));

    /* Reject bad year, hour, non-numeric, empty */
    CHECK(!koleos_ota_parse_time_fields("2023", "12", "23", "10", "0", "0", "0", &dt));
    CHECK(!koleos_ota_parse_time_fields("2026", "12", "23", "24", "0", "0", "0", &dt));
    CHECK(!koleos_ota_parse_time_fields("2026", "12a", "23", "10", "0", "0", "0", &dt));
    CHECK(!koleos_ota_parse_time_fields("", "12", "23", "10", "0", "0", "0", &dt));
    CHECK(!koleos_ota_datetime_valid(NULL));

    /* Time sync status resolution and display labels */
    CHECK(koleos_ota_resolve_time_sync(false, true, KOLEOS_TIME_SRC_NONE) == KOLEOS_TIME_SYNCING);
    CHECK(koleos_ota_resolve_time_sync(true, true, KOLEOS_TIME_SRC_AP) == KOLEOS_TIME_SYNCING);
    CHECK(!koleos_ota_time_is_synced(KOLEOS_TIME_SYNCING));
    CHECK(strcmp(koleos_ota_time_sync_label(KOLEOS_TIME_SYNCING), "SYNCING TIME...") == 0);

    CHECK(koleos_ota_resolve_time_sync(false, false, KOLEOS_TIME_SRC_NONE) == KOLEOS_TIME_NOT_SYNCED);
    CHECK(!koleos_ota_time_is_synced(KOLEOS_TIME_NOT_SYNCED));
    CHECK(strcmp(koleos_ota_time_sync_label(KOLEOS_TIME_NOT_SYNCED), "TIME NOT SYNCED") == 0);

    CHECK(koleos_ota_resolve_time_sync(true, false, KOLEOS_TIME_SRC_NONE) == KOLEOS_TIME_SYNCED_RTC);
    CHECK(koleos_ota_time_is_synced(KOLEOS_TIME_SYNCED_RTC));
    CHECK(strcmp(koleos_ota_time_sync_label(KOLEOS_TIME_SYNCED_RTC), "TIME SYNCED - RTC") == 0);

    CHECK(koleos_ota_resolve_time_sync(true, false, KOLEOS_TIME_SRC_NTP) == KOLEOS_TIME_SYNCED_NTP);
    CHECK(koleos_ota_time_is_synced(KOLEOS_TIME_SYNCED_NTP));
    CHECK(strcmp(koleos_ota_time_sync_label(KOLEOS_TIME_SYNCED_NTP), "TIME SYNCED - NTP") == 0);

    CHECK(koleos_ota_resolve_time_sync(true, false, KOLEOS_TIME_SRC_AP) == KOLEOS_TIME_SYNCED_AP);
    CHECK(koleos_ota_time_is_synced(KOLEOS_TIME_SYNCED_AP));
    CHECK(strcmp(koleos_ota_time_sync_label(KOLEOS_TIME_SYNCED_AP), "TIME SYNCED - AP") == 0);
}

static void test_traffic_light_preemption(void)
{
    koleos_tl_packet_t pkt;
    koleos_tl_state_t st;
    koleos_tl_view_t v;

    /* Compact ASCII and JSON parsing */
    CHECK(koleos_tl_parse_packet((const uint8_t *)"R:5", 3, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_RED && pkt.has_countdown && pkt.countdown_s == 5);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"RED:12", 6, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_RED && pkt.has_countdown && pkt.countdown_s == 12);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"r 4", 3, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_RED && pkt.has_countdown && pkt.countdown_s == 4);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"G", 1, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_GREEN && !pkt.has_countdown);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"Y:3", 3, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_YELLOW && pkt.has_countdown && pkt.countdown_s == 3);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"C", 1, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_NONE);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"{\"state\":\"red\",\"countdown\":5}", 29, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_RED && pkt.has_countdown && pkt.countdown_s == 5);

    CHECK(koleos_tl_parse_packet((const uint8_t *)"{\"s\":\"G\"}", 9, &pkt));
    CHECK(pkt.light == KOLEOS_TL_LIGHT_GREEN);

    CHECK(!koleos_tl_parse_packet((const uint8_t *)"", 0, &pkt));
    CHECK(!koleos_tl_parse_packet((const uint8_t *)"XYZ:99", 6, &pkt));

    /* Steady green without prior red wait should NOT preempt */
    koleos_tl_init(&st);
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_GREEN, .countdown_s = 0, .has_countdown = false };
    koleos_tl_apply_packet(&st, &pkt, 1000u);
    koleos_tl_tick(&st, 1000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_NONE && !v.preempt);

    /* Red 8s -> WAIT (non-preemptive), crosses 5s -> PREEMPT_RED with 200ms flash */
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_RED, .countdown_s = 8, .has_countdown = true };
    koleos_tl_apply_packet(&st, &pkt, 1000u);
    koleos_tl_tick(&st, 2000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_WAIT && !v.preempt && v.remaining_sec == 7);

    koleos_tl_tick(&st, 4000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_PREEMPT_RED && v.preempt && v.remaining_sec == 5 && v.flash_on);
    koleos_tl_tick(&st, 4200u, false, true, &v);
    CHECK(v.preempt && !v.flash_on);
    koleos_tl_tick(&st, 4400u, false, true, &v);
    CHECK(v.preempt && v.flash_on);

    /* Suppression (e.g. OTA flashing) hides preemption */
    koleos_tl_tick(&st, 4500u, true, true, &v);
    CHECK(!v.preempt && v.suppressed);

    /* Green turns on -> 1000ms GO hold, then restores normal display */
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_GREEN, .countdown_s = 0, .has_countdown = false };
    koleos_tl_apply_packet(&st, &pkt, 5000u);
    koleos_tl_tick(&st, 5000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_PREEMPT_GREEN && v.preempt && v.green_hold_left_ms == 1000u);
    /* Disconnect during green hold lets the 1s GO finish */
    koleos_tl_on_disconnect(&st);
    koleos_tl_tick(&st, 5500u, false, false, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_PREEMPT_GREEN && v.preempt);
    koleos_tl_tick(&st, 6000u, false, false, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_NONE && !v.preempt);

    /* Stale timeout (8000ms) and disconnect clear active red */
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_RED, .countdown_s = 12, .has_countdown = true };
    koleos_tl_apply_packet(&st, &pkt, 10000u);
    koleos_tl_tick(&st, 17999u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_PREEMPT_RED);
    koleos_tl_tick(&st, 18000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_NONE && !v.preempt);

    /* Zero grace window (2000ms) */
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_RED, .countdown_s = 2, .has_countdown = true };
    koleos_tl_apply_packet(&st, &pkt, 20000u);
    koleos_tl_tick(&st, 23999u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_PREEMPT_RED && v.preempt);
    koleos_tl_tick(&st, 24000u, false, true, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_NONE && !v.preempt);

    /* Disconnect clears active red flash immediately */
    pkt = (koleos_tl_packet_t){ .light = KOLEOS_TL_LIGHT_RED, .countdown_s = 4, .has_countdown = true };
    koleos_tl_apply_packet(&st, &pkt, 30000u);
    koleos_tl_on_disconnect(&st);
    koleos_tl_tick(&st, 30100u, false, false, &v);
    CHECK(v.phase == KOLEOS_TL_PHASE_NONE && !v.preempt);
}

static void test_ota_sd_helpers(void)
{
    char dec[80];
    char json[512];
    koleos_ota_sd_file_t files[3];

    CHECK(koleos_ota_sd_name_valid("CAN001.CSV"));
    CHECK(koleos_ota_sd_name_valid("boot.kba"));
    CHECK(koleos_ota_sd_name_valid("log-2026_12-25.txt"));
    CHECK(!koleos_ota_sd_name_valid(NULL));
    CHECK(!koleos_ota_sd_name_valid(""));
    CHECK(!koleos_ota_sd_name_valid("."));
    CHECK(!koleos_ota_sd_name_valid(".."));
    CHECK(!koleos_ota_sd_name_valid(".hidden"));
    CHECK(!koleos_ota_sd_name_valid("../CAN001.CSV"));
    CHECK(!koleos_ota_sd_name_valid("dir/CAN001.CSV"));
    CHECK(!koleos_ota_sd_name_valid("dir\\CAN001.CSV"));
    CHECK(!koleos_ota_sd_name_valid("a..b.csv"));
    CHECK(!koleos_ota_sd_name_valid("bad name.csv"));
    CHECK(!koleos_ota_sd_name_valid("bad\"name.csv"));
    CHECK(!koleos_ota_sd_name_valid("bad\nname.csv"));
    CHECK(!koleos_ota_sd_name_valid("bad:name.csv"));
    /* 65 chars exceeds KOLEOS_OTA_SD_NAME_MAX (64) */
    CHECK(!koleos_ota_sd_name_valid(
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"));

    CHECK(koleos_ota_url_decode_strict("CAN001.CSV", dec, sizeof(dec)));
    CHECK(strcmp(dec, "CAN001.CSV") == 0);
    CHECK(koleos_ota_url_decode_strict("CAN%30%301.CSV", dec, sizeof(dec)));
    CHECK(strcmp(dec, "CAN001.CSV") == 0);
    CHECK(koleos_ota_url_decode_strict("..%2Fsecret", dec, sizeof(dec)));
    CHECK(!koleos_ota_sd_name_valid(dec));
    CHECK(!koleos_ota_url_decode_strict("CAN001.CSV%00.txt", dec, sizeof(dec)));
    CHECK(!koleos_ota_url_decode_strict("CAN%2", dec, sizeof(dec)));
    CHECK(!koleos_ota_url_decode_strict("CAN%ZZ.CSV", dec, sizeof(dec)));
    CHECK(!koleos_ota_url_decode_strict("CAN001.CSV", dec, 5));

    CHECK(strcmp(koleos_ota_sd_content_type("CAN001.CSV"), "text/csv; charset=utf-8") == 0);
    CHECK(strcmp(koleos_ota_sd_content_type("note.TXT"), "text/plain; charset=utf-8") == 0);
    CHECK(strcmp(koleos_ota_sd_content_type("cfg.json"), "application/json; charset=utf-8") == 0);
    CHECK(strcmp(koleos_ota_sd_content_type("boot.kba"), "application/octet-stream") == 0);
    CHECK(strcmp(koleos_ota_sd_content_type("NOEXT"), "application/octet-stream") == 0);

    memset(files, 0, sizeof(files));
    strcpy(files[0].name, "CAN001.CSV");
    files[0].size = 100u;
    strcpy(files[1].name, "CAN012.CSV");
    files[1].size = 2048u;
    strcpy(files[2].name, "boot.kba");
    files[2].size = 65536u;
    koleos_ota_sd_sort_desc(files, 3);
    CHECK(strcmp(files[0].name, "boot.kba") == 0);
    CHECK(strcmp(files[1].name, "CAN012.CSV") == 0);
    CHECK(strcmp(files[2].name, "CAN001.CSV") == 0);

    CHECK(koleos_ota_sd_list_json(files, 3, true, json, sizeof(json)));
    CHECK(strcmp(json,
                 "{\"ok\":true,\"files\":["
                 "{\"name\":\"boot.kba\",\"size\":65536},"
                 "{\"name\":\"CAN012.CSV\",\"size\":2048},"
                 "{\"name\":\"CAN001.CSV\",\"size\":100}]}") == 0);
    CHECK(koleos_ota_sd_list_json(NULL, 0, false, json, sizeof(json)));
    CHECK(strcmp(json, "{\"ok\":false,\"files\":[]}") == 0);
    CHECK(!koleos_ota_sd_list_json(files, 3, true, json, 40));
}

static void test_real_car_can001_log(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 1000);

    /* 0x573 DistanceTotalizer: 07 AF 0C 61 00 -> 80570.30 km (matches 763 22 02 07 = 80570 km) */
    uint8_t odo573[] = {0x07, 0xAF, 0x0C, 0x61, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_DISTANCE_TOTAL, odo573, 5));
    CHECK(t.odometer_km.valid);
    CHECK(t.odometer_km.value == 80570u);
    uint8_t odo573_sna[] = {0xFF, 0xFF, 0xFF, 0xF0, 0x00};
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_DISTANCE_TOTAL, odo573_sna, 5));
    CHECK(t.odometer_km.value == 80570u);
    CHECK(!koleos_decode_passive(&t, KOLEOS_ID_DISTANCE_TOTAL, odo573, 3));

    /* 0x0E1 steering uncalibrated/invalid sentinel: FF FF FF FF FF FF 68 9D */
    uint8_t sas_ok[] = {0x80, 0x63, 0x7F, 0x9C, 0x00, 0x00, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_STEERING, sas_ok, 8));
    CHECK(t.steer_deg.valid && t.steer_rate_dps.valid);
    uint8_t sas_sna[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x68, 0x9D};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_STEERING, sas_sna, 8));
    CHECK(!t.steer_deg.valid);
    CHECK(!t.steer_rate_dps.valid);

    /* 0x549 parked TPMS: status 0 with raw 0xFF must be treated as offline/invalid */
    uint8_t tpms_park[] = {0x80, 0x00, 0xFF, 0xFF, 0xFF, 0xFF};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_TPMS, tpms_park, 6));
    for (int i = 0; i < KOLEOS_TIRE_COUNT; ++i) {
        CHECK(!t.tire[i].online);
        CHECK(!t.tire[i].pressure_valid);
        CHECK(t.tire[i].pressure_raw == KOLEOS_TPMS_OFFLINE_RAW);
    }

    /* BCM UDS TPMS invalid sentinels: pressure 0x03FF, temp 0x7F */
    uint8_t p_sna[] = {0x03, 0xFF};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_0, p_sna, 2));
    CHECK(!t.tpms_slot[0].pressure_valid);
    CHECK(t.tpms_slot[0].pressure_raw == 0x03FFu);
    CHECK_NEAR(t.tpms_slot[0].pressure_bar, 0.0f, 0.0001f);
    uint8_t t_sna[] = {0x7F};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_0, t_sna, 1));
    CHECK(!t.tpms_slot[0].temp_valid);
    CHECK(t.tpms_slot[0].temp_raw == 0x7Fu);

    /* Cross-checks from CAN001.CSV: 0x224 SOC = 74.0%, 0x450 volt = 12.18 V, 0x2BE/0x503 dimmer = 80% */
    uint8_t soc224[] = {0x88, 0x4E, 0xCA, 0xFC, 0x00, 0x94, 0x0F, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SOC, soc224, 8));
    CHECK_NEAR(t.battery_soc_pct.value, 74.0f, 0.01f);
    uint8_t v450[] = {0x40, 0x67, 0x88, 0x40};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BATT_VOLT, v450, 4));
    CHECK_NEAR(t.module_voltage_v.value, 12.18f, 0.01f);
    uint8_t c2be[] = {0xCF, 0x41, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, c2be, 3));
    CHECK(t.cluster_skin_valid && t.cluster_skin == KOLEOS_SKIN_ECO);
    CHECK_NEAR(t.dimmer_pct.value, 80.0f, 0.01f);
    /* After 0x2BE expires, 0x503 agrees on 80% dimmer */
    rx(&t, 1000 + KOLEOS_PASSIVE_HOLD_US + 1);
    uint8_t u503[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x40};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_USER_PREF_R2, u503, 7));
    CHECK_NEAR(t.dimmer_pct.value, 80.0f, 0.01f);
    /* 0x44E fuel 8 L + day=0, 0x459 day=0 */
    uint8_t f44e[] = {0x86, 0x2C, 0xC8, 0xE1, 0x08, 0x40, 0x2C, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL, f44e, 8));
    CHECK_NEAR(t.fuel_raw_l.value, 8.0f, 0.01f);
    CHECK(t.day_night_valid && !t.is_night);
    /* 0x529 color=1, intensity=0 */
    uint8_t m529[] = {0x00, 0x00, 0x05, 0x08, 0x00, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, m529, 7));
    CHECK(t.ambi_color_valid && t.ambi_color == 1u);
    CHECK_NEAR(t.ambi_intensity_pct.value, 0.0f, 0.01f);
    /* BCM 22 41 02 slot map & 22 40 EE status */
    uint8_t pos_map[] = {0x00, 0x03, 0x01, 0x02};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_POS, pos_map, 4));
    CHECK(t.tpms_pos_valid && t.tpms_pos[0] == 0 && t.tpms_pos[1] == 3 &&
          t.tpms_pos[2] == 1 && t.tpms_pos[3] == 2);
}

static void test_real_car_can002_log(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 10000);

    /* 0x15C engine: 34 75 38 93 88 2C F6 00 -> rpm=1678.6, trq=52.5 Nm, pedal=22.375% */
    uint8_t e15c[] = {0x34, 0x75, 0x38, 0x93, 0x88, 0x2C, 0xF6, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_ENGINE, e15c, 8));
    CHECK_NEAR(t.rpm.value, 1678.625f, 0.01f);
    CHECK_NEAR(t.torque_nm.value, 52.5f, 0.01f);
    CHECK_NEAR(t.accel_pct.value, 22.375f, 0.01f);

    /* 0x15A powertrain setpoint: 46 80 10 D8 00 00 -> 8.375% */
    uint8_t p15a[] = {0x46, 0x80, 0x10, 0xD8, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_PT_SETPOINT, p15a, 6));
    CHECK_NEAR(t.pt_setpoint_pct.value, 8.375f, 0.01f);

    /* 0x0E1 real steering: 7F D9 7F FF ... -> -3.8 deg, 0.0 dps */
    uint8_t s0e1[] = {0x7F, 0xD9, 0x7F, 0xFF, 0x7F, 0xD7, 0xA2, 0x31};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_STEERING, s0e1, 8));
    CHECK(t.steer_deg.valid && t.steer_rate_dps.valid);
    CHECK_NEAR(t.steer_deg.value, -3.8f, 0.05f);
    CHECK_NEAR(t.steer_rate_dps.value, 0.0f, 0.05f);

    /* 0x41F gear display: 20 00 00 -> i0 bo0 bl5 = 4 (D) */
    uint8_t g41f[] = {0x20, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_GEAR_DISPLAY, g41f, 3));
    CHECK(t.gear_valid && t.gear == KOLEOS_GEAR_D);

    /* 0x411 coolant 70 -> 30 C, 0x3A8 CVT oil 0x44 -> 28 C */
    uint8_t c411[] = {0x46, 0x16, 0x1F, 0x02, 0x00, 0x00, 0x00, 0x39};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, c411, 8));
    CHECK_NEAR(t.coolant_c.value, 30.0f, 0.01f);
    uint8_t cvt3a8[] = {0x44, 0x00, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_CVT_OIL, cvt3a8, 4));
    CHECK_NEAR(t.cvt_oil_c.value, 28.0f, 0.01f);

    /* 0x412 rolling fuel injection counter (with uint8 wraparound 0xF3 -> 0x02 = +15 LSB) */
    uint8_t f0 = 0xF3;
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, &f0, 1));
    CHECK(!t.fuel_rate_lph.valid);
    rx(&t, 10000 + 500000);
    uint8_t f1 = 0xFF;
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, &f1, 1));
    CHECK(!t.fuel_rate_lph.valid);
    rx(&t, 10000 + 1000000);
    uint8_t f2 = 0x02;
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, &f2, 1));
    CHECK(t.fuel_rate_lph.valid);
    CHECK_NEAR(t.fuel_rate_lph.value, 15.0f * 0.288f, 0.01f);

    /* 0x454 brake switch: 0x20 released, 0x40 debounce hold, 0x80 pressed */
    uint8_t b_rel[] = {0xEA, 0x0F, 0x20, 0x00, 0x86, 0x55, 0x04, 0x08};
    uint8_t b_mid[] = {0xEA, 0x0F, 0x40, 0x00, 0x86, 0x55, 0x04, 0x08};
    uint8_t b_on[]  = {0xEA, 0x0F, 0x80, 0x00, 0x86, 0x55, 0x04, 0x08};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b_rel, 8));
    CHECK(t.brake_valid && !t.brake_pressed);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b_mid, 8));
    CHECK(t.brake_valid && !t.brake_pressed);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b_on, 8));
    CHECK(t.brake_valid && t.brake_pressed);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b_mid, 8));
    CHECK(t.brake_valid && t.brake_pressed);
    /* After 0x454 expires, 0x194 B5 echo updates brake state (0xD0 = released, 0x10 = pressed) */
    rx(&t, 10000 + 1000000 + KOLEOS_PASSIVE_HOLD_US + 1);
    uint8_t r194_rel[] = {0xFE, 0x32, 0x24, 0x08, 0x03, 0xD0};
    uint8_t r194_on[]  = {0xFE, 0x32, 0x1F, 0x08, 0x03, 0x10};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_RANGE, r194_rel, 6));
    CHECK(t.brake_valid && !t.brake_pressed);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_RANGE, r194_on, 6));
    CHECK(t.brake_valid && t.brake_pressed);

    /* 0x453 turn signals: solid active bits (0x08 left, 0x10 right; verified by CAN005.CSV) */
    uint8_t l_off[] = {0xE5, 0x80, 0x00, 0x02, 0xC0, 0x00};
    uint8_t l_l_solid[] = {0xE5, 0x88, 0x00, 0x02, 0xC0, 0x00};
    uint8_t l_l_flash[] = {0xE5, 0x89, 0x00, 0x02, 0xC0, 0x00};
    uint8_t l_r_solid[] = {0xE5, 0x90, 0x00, 0x02, 0xC0, 0x00};
    uint8_t l_r_flash[] = {0xE5, 0x92, 0x00, 0x02, 0xC0, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, l_off, 6));
    CHECK(t.turn_right_valid && !t.turn_right_on && t.turn_left_valid && !t.turn_left_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, l_l_solid, 6));
    CHECK(t.turn_left_on && !t.turn_right_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, l_l_flash, 6));
    CHECK(t.turn_left_on && !t.turn_right_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, l_r_solid, 6));
    CHECK(!t.turn_left_on && t.turn_right_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, l_r_flash, 6));
    CHECK(!t.turn_left_on && t.turn_right_on);

    /* TPMS real-car slot->wheel mapping: slot 1 -> pos 3 (KOLEOS_TIRE_RL)
     * 0x549 B4=0x4C (2.28 bar) matched UDS 765 8012=0x0131 (2.2875 bar) + 8013=0x21 (3 C). */
    uint8_t p549[] = {0x80, 0x00, 0xFF, 0xFF, 0x4C, 0xFF};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_TPMS, p549, 6));
    CHECK(t.tire[KOLEOS_TIRE_RL].online && t.tire[KOLEOS_TIRE_RL].pressure_valid);
    CHECK_NEAR(t.tire[KOLEOS_TIRE_RL].pressure_bar, 2.28f, 0.01f);
    CHECK(!t.tire[KOLEOS_TIRE_FL].online && !t.tire[KOLEOS_TIRE_FR].online &&
          !t.tire[KOLEOS_TIRE_RR].online);
    uint8_t pos_map[] = {0x00, 0x03, 0x01, 0x02};
    uint8_t slot1_p[] = {0x01, 0x31};
    uint8_t slot1_t[] = {0x21};
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_PRESS_1, slot1_p, 2));
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TEMP_1, slot1_t, 1));
    CHECK(koleos_uds_apply_payload(&t, KOLEOS_UDS_BCM_RSP, KOLEOS_DID_BCM_TPMS_POS, pos_map, 4));
    CHECK(t.tire[KOLEOS_TIRE_RL].temp_valid);
    CHECK_NEAR(t.tire[KOLEOS_TIRE_RL].temp_c, 3.0f, 0.01f);
    CHECK(!t.tire[KOLEOS_TIRE_FL].temp_valid);

    /* 0x529 all 5 ambient colors: 0x08 -> 1, 0x10 -> 2, 0x18 -> 3, 0x20 -> 4, 0x28 -> 5 */
    for (uint8_t c = 1; c <= 5; ++c) {
        uint8_t m529[] = {0x00, 0x00, 0x05, (uint8_t)(c << 3), 0x00, 0x00, 0x00};
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, m529, 7));
        CHECK(t.ambi_color_valid && t.ambi_color == c);
    }

    /* 0x2BE all 4 skins (raw 0<->3 swapped for S1/S4) + 80% dimmer */
    const koleos_cluster_skin_t exp_2be_skin[4] = {
        KOLEOS_SKIN_DYNAMIC, KOLEOS_SKIN_COMFORT, KOLEOS_SKIN_NORMAL, KOLEOS_SKIN_ECO
    };
    for (uint8_t s = 0; s < 4; ++s) {
        uint8_t c2be[] = {(uint8_t)((s << 6) | 0x0Du), 0x41, 0x00};
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, c2be, 3));
        CHECK(t.cluster_skin_valid && t.cluster_skin == exp_2be_skin[s]);
        CHECK_NEAR(t.dimmer_pct.value, 80.0f, 0.01f);
    }

    /* TCM NRC 0x7F negative response must be rejected cleanly */
    uint8_t tcm_nrc[] = {0x03, 0x7F, 0x22, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t pay[8];
    uint8_t plen = 0;
    CHECK(koleos_uds_parse_read_response(tcm_nrc, 8, KOLEOS_DID_TCM_CVT_OIL,
                                         pay, sizeof(pay), &plen) == KOLEOS_UDS_NEGATIVE);
}

static void test_real_car_can005_log(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    rx(&t, 10000);

    /* 0x583 B1 bit6: 0x00 buckled, 0x40 unbuckled */
    uint8_t belt_on[]  = {0x00, 0x00, 0x00, 0x00};
    uint8_t belt_off[] = {0x00, 0x40, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SEATBELT, belt_on, 4));
    CHECK(t.seatbelt_valid && !t.seatbelt_unfastened);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SEATBELT, belt_off, 4));
    CHECK(t.seatbelt_valid && t.seatbelt_unfastened);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_SEATBELT, belt_on, 4));
    CHECK(t.seatbelt_valid && !t.seatbelt_unfastened);

    /* 0x5D9 B0 bit4 EPB primary + 0x454 B7 backup after passive hold expires */
    uint8_t epb_rel[] = {0x00, 0x00, 0x00};
    uint8_t epb_app[] = {0x10, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_EPB, epb_rel, 3));
    CHECK(t.epb_valid && !t.epb_applied);
    uint8_t b7_app[] = {0xEA, 0x0F, 0x20, 0x00, 0x86, 0x55, 0x04, 0x10};
    uint8_t b7_rel[] = {0xEA, 0x0F, 0x20, 0x00, 0x86, 0x55, 0x04, 0x08};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b7_app, 8));
    CHECK(t.epb_valid && !t.epb_applied); /* 0x5D9 still fresh */
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_EPB, epb_app, 3));
    CHECK(t.epb_valid && t.epb_applied);
    rx(&t, 10000 + KOLEOS_PASSIVE_HOLD_US + 1);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b7_rel, 8));
    CHECK(t.epb_valid && !t.epb_applied);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BRAKE_STATUS, b7_app, 8));
    CHECK(t.epb_valid && t.epb_applied);

    /* 0x453 exterior lights: OFF (E4 00 80), POS (E5 00 00), LOW (E5 80 00), HIGH (E5 C0 00) */
    uint8_t lt_off[]  = {0xE4, 0x00, 0x80};
    uint8_t lt_pos[]  = {0xE5, 0x00, 0x00};
    uint8_t lt_low[]  = {0xE5, 0x80, 0x00};
    uint8_t lt_high[] = {0xE5, 0xC0, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, lt_off, 3));
    CHECK(t.lights_valid && !t.light_pos_on && !t.light_low_on && !t.light_high_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, lt_pos, 3));
    CHECK(t.lights_valid && t.light_pos_on && !t.light_low_on && !t.light_high_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, lt_low, 3));
    CHECK(t.lights_valid && t.light_pos_on && t.light_low_on && !t.light_high_on);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_LIGHT_STATUS, lt_high, 3));
    CHECK(t.lights_valid && t.light_pos_on && t.light_low_on && t.light_high_on);

    /* 0x459 B4 bit0 hazard + B7 bit6 is_night; 0x44E B5 bit1 is_night */
    uint8_t bcm_haz_night[] = {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x40};
    uint8_t bcm_off_day[]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_haz_night, 8));
    CHECK(t.hazard_valid && t.hazard_on);
    CHECK(t.day_night_valid && t.is_night);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_BCM_STATUS_R1, bcm_off_day, 8));
    CHECK(t.hazard_valid && !t.hazard_on);
    CHECK(t.day_night_valid && !t.is_night);
    uint8_t f44e_night[] = {0x86, 0x2C, 0xC8, 0xE1, 0x08, 0x02, 0x2C, 0x00};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL, f44e_night, 8));
    CHECK(t.day_night_valid && t.is_night);

    /* 0x412 B3 cruise/limiter standby: 0x08 OFF, 0x58 CRUISE, 0x28 LIMITER */
    uint8_t cc_off[] = {0x10, 0x00, 0x00, 0x08};
    uint8_t cc_on[]  = {0x11, 0x00, 0x00, 0x58};
    uint8_t cc_lim[] = {0x12, 0x00, 0x00, 0x28};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, cc_off, 4));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_OFF);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, cc_on, 4));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_ON);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, cc_lim, 4));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_LIMITER);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_FUEL_INJ, cc_off, 4));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_OFF);

    /* 0x411 B4 bit7 Auto Start-Stop: 0x80 OFF, 0x00 ON */
    uint8_t ss_off[] = {0x46, 0x16, 0x1F, 0x02, 0x80, 0x00, 0x00, 0x39};
    uint8_t ss_on[]  = {0x46, 0x16, 0x1F, 0x02, 0x00, 0x00, 0x00, 0x39};
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, ss_off, 8));
    CHECK(t.start_stop_valid && t.start_stop_off);
    CHECK(koleos_decode_passive(&t, KOLEOS_ID_COOLANT, ss_on, 8));
    CHECK(t.start_stop_valid && !t.start_stop_off);

    /* 0x45A B2[2:0] all 5 Multi-Sense drive modes + CAN005 real-car 0x2BE / 0x503 + 0x529 pairing */
    const uint8_t mode_bytes[5] = {0x79, 0x7A, 0x3B, 0xBC, 0x3D};
    const koleos_drive_mode_t mode_exp[5] = {
        KOLEOS_DRIVE_MODE_ECO, KOLEOS_DRIVE_MODE_COMFORT, KOLEOS_DRIVE_MODE_NEUTRAL,
        KOLEOS_DRIVE_MODE_SPORT, KOLEOS_DRIVE_MODE_PERSO
    };
    const char *mode_lbl[5] = {"ECO", "COMFORT", "NEUTRAL", "SPORT", "PERSO"};
    const uint8_t can005_col[5] = {1u, 3u, 5u, 2u, 4u}; /* Green, Blue, Gold, Red, Purple */
    const koleos_cluster_skin_t can005_skin[5] = {
        KOLEOS_SKIN_ECO, KOLEOS_SKIN_ECO, KOLEOS_SKIN_ECO,
        KOLEOS_SKIN_ECO, KOLEOS_SKIN_NORMAL
    };
    const uint8_t can005_raw[5] = {3u, 3u, 3u, 3u, 2u};
    for (int i = 0; i < 5; ++i) {
        uint8_t dm[] = {0x00, 0x00, mode_bytes[i], 0x00, 0x00};
        uint8_t c2be[] = {(uint8_t)((can005_raw[i] << 6) | 0x0Du), 0x41, 0x00};
        uint8_t m529[] = {0x00, 0x00, 0x05, (uint8_t)(can005_col[i] << 3), 0x00, 0x00, 0x00};
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_DRIVE_MODE, dm, 5));
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_CLUSTER_R4, c2be, 3));
        CHECK(koleos_decode_passive(&t, KOLEOS_ID_MM_MMI_R1, m529, 7));
        CHECK(t.drive_mode_valid && t.drive_mode == mode_exp[i]);
        CHECK(koleos_resolve_p1_skin(&t) == can005_skin[i]);
        CHECK(koleos_resolve_p1_color(&t) == can005_col[i]);
        CHECK(strcmp(koleos_p1_status_label(&t), mode_lbl[i]) == 0);
    }
    CHECK(strcmp(koleos_drive_mode_label(KOLEOS_DRIVE_MODE_UNKNOWN), "UNKNOWN") == 0);
}

static void test_manual_shift_and_auto_pages(void)
{
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    koleos_shift_advice_t adv;

    /* Non-manual gear stays SHIFT_NONE */
    t.gear_valid = true;
    t.gear = KOLEOS_GEAR_D;
    t.rpm.valid = true;
    t.rpm.value = 3800.0f;
    t.speed_kmh.valid = true;
    t.speed_kmh.value = 60.0f;
    t.accel_pct.valid = true;
    t.accel_pct.value = 20.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_NONE);

    /* ECO gentle throttle (20%): M2 ref 15-35 km/h, 1900 optimal, >=2250 upshift, hysteresis down to 2000 */
    t.gear = KOLEOS_GEAR_M2;
    t.speed_kmh.value = 26.0f;
    t.rpm.value = 1900.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);
    CHECK(adv.mode == KOLEOS_SHIFT_MODE_ECO);
    CHECK(adv.current_gear_num == 2u);
    CHECK(adv.ref_spd_min_kmh == 15u);
    CHECK(adv.ref_spd_max_kmh == 35u);
    CHECK(adv.tcc_locked_est == true);

    t.rpm.value = 2300.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);
    CHECK(adv.target_gear_num == 3u);

    t.rpm.value = 2050.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP); /* hysteresis holds above 2000 */

    t.rpm.value = 1950.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);

    /* Speed-assisted ECO upshift: M2 at 36 km/h (>=35) and 2000 rpm prompts M3 */
    t.speed_kmh.value = 36.0f;
    t.rpm.value = 2000.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);
    CHECK(adv.target_gear_num == 3u);

    /* Power/overtake mode (80%): up at 4600 (5200 at >=85%), urgent at 5900, power downshift <3200 */
    t.gear = KOLEOS_GEAR_M3;
    t.speed_kmh.value = 48.0f;
    t.accel_pct.value = 80.0f;
    t.rpm.value = 2800.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.mode == KOLEOS_SHIFT_MODE_POWER);
    CHECK(adv.hint == KOLEOS_SHIFT_DOWN); /* pull into 3500-4500 peak torque band */
    CHECK(adv.target_gear_num == 2u);

    t.rpm.value = 3900.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);

    t.rpm.value = 4650.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);
    CHECK(adv.target_gear_num == 4u);

    t.accel_pct.value = 90.0f;
    t.rpm.value = 4900.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD); /* >=85% holds until 5200 */

    t.rpm.value = 5250.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);

    t.rpm.value = 5950.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_UP_URGENT);
    CHECK(adv.target_gear_num == 4u);

    /* Top gear M7 never suggests M8 upshift */
    t.gear = KOLEOS_GEAR_M7;
    t.speed_kmh.value = 110.0f;
    t.rpm.value = 6100.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);
    CHECK(adv.ref_spd_min_kmh == 90u);
    CHECK(adv.ref_spd_max_kmh == 0u);

    /* Anti-stall downshift (<1200 rpm) in M3 at speed >=10 km/h, plus hysteresis to 1400 */
    t.gear = KOLEOS_GEAR_M3;
    t.accel_pct.value = 25.0f;
    t.speed_kmh.value = 34.0f;
    t.rpm.value = 1150.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_DOWN);
    CHECK(adv.target_gear_num == 2u);

    t.rpm.value = 1350.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_DOWN); /* hysteresis holds below 1400 */

    t.rpm.value = 1480.0f;
    koleos_eval_shift(&t, adv.hint, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);

    /* Anti-lug protection: M5 at 30 km/h suggests 2-gear drop to M3 */
    t.gear = KOLEOS_GEAR_M5;
    t.speed_kmh.value = 30.0f;
    t.rpm.value = 1600.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_DOWN);
    CHECK(adv.target_gear_num == 3u);

    /* Downhill engine braking: off-throttle in M2 at 40 km/h holds up to 4500 rpm */
    t.gear = KOLEOS_GEAR_M2;
    t.accel_pct.value = 0.0f;
    t.speed_kmh.value = 40.0f;
    t.rpm.value = 3500.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.mode == KOLEOS_SHIFT_MODE_ENG_BRAKE);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);

    t.rpm.value = 4600.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.mode == KOLEOS_SHIFT_MODE_ENG_BRAKE);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);

    /* CVT oil >= 110 C protection overrides heavy throttle and caps upshift at 2500 rpm */
    t.gear = KOLEOS_GEAR_M3;
    t.accel_pct.value = 80.0f;
    t.speed_kmh.value = 45.0f;
    t.rpm.value = 2600.0f;
    t.cvt_oil_c.valid = true;
    t.cvt_oil_c.value = 112.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.mode == KOLEOS_SHIFT_MODE_CVT_PROT);
    CHECK(adv.cvt_overtemp == true);
    CHECK(adv.hint == KOLEOS_SHIFT_UP);
    t.cvt_oil_c.valid = false;

    /* Stopped in M2 or in M1 never demands downshift; TCC unlocked below 25 km/h */
    t.gear = KOLEOS_GEAR_M2;
    t.accel_pct.value = 20.0f;
    t.speed_kmh.value = 0.0f;
    t.rpm.value = 780.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);
    CHECK(adv.tcc_locked_est == false);

    t.gear = KOLEOS_GEAR_M1;
    t.speed_kmh.value = 15.0f;
    t.rpm.value = 1100.0f;
    koleos_eval_shift(&t, KOLEOS_SHIFT_NONE, &adv);
    CHECK(adv.hint == KOLEOS_SHIFT_HOLD);
    CHECK(adv.tcc_locked_est == false);

    /* Auto page coordinator: boot guard, OTA guard, M->P8, D->P1, ignition off->P6 */
    koleos_auto_page_t ap;
    koleos_auto_page_init(&ap);
    t.gear = KOLEOS_GEAR_M2;
    t.rpm.value = 2100.0f;
    t.speed_kmh.value = 45.0f;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, false, 1000u) == -1); /* boot not done */
    t.gear = KOLEOS_GEAR_D;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 3200u) == -1);  /* starts in D -> stay */

    /* OTA busy blocks auto switch */
    t.gear = KOLEOS_GEAR_M2;
    CHECK(koleos_auto_page_step(&ap, &t, false, true, true, 3300u) == -1);

    /* Entering M triggers P8 (7); staying in M3 doesn't re-trigger; returning D -> P1 (0) */
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 3400u) == 7);
    t.gear = KOLEOS_GEAR_M3;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 3500u) == -1);
    t.gear = KOLEOS_GEAR_D;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 3600u) == 0);

    /* Red-light Auto Start-Stop pause in D with start_stop_off=false must NOT switch to P6 */
    t.start_stop_valid = true;
    t.start_stop_off = false;
    t.speed_kmh.value = 0.0f;
    t.rpm.value = 0.0f;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 4000u) == -1);
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 4600u) == -1);

    /* Shift to P & shut off engine -> debounces 400 ms -> auto-switches to P6 (5) */
    t.gear = KOLEOS_GEAR_P;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 5000u) == -1);
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 5250u) == -1);
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 5450u) == 5);
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 5600u) == -1); /* one-shot */

    /* Engine restart returns from P6 to P1 (0) */
    t.rpm.value = 850.0f;
    t.gear = KOLEOS_GEAR_D;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 7000u) == 0);

    /* Drive mode change jumps back to P1 (0), same mode doesn't re-trigger */
    t.drive_mode_valid = true;
    t.drive_mode = KOLEOS_DRIVE_MODE_COMFORT;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 7500u) == -1); /* initial baseline */
    t.drive_mode = KOLEOS_DRIVE_MODE_SPORT;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 7600u) == 0);
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 7700u) == -1);
    t.drive_mode = KOLEOS_DRIVE_MODE_ECO;
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 7800u) == 0);

    /* Real-car SWC003.CSV: 0x412 B3 (0x08 OFF, 0x28 limiter standby, 0x18 limiter active) */
    vehicle_telemetry_init(&t);
    const uint8_t f_off[8]  = {0x40, 0x40, 0xFE, 0x08, 0x75, 0x30, 0x08, 0x00};
    const uint8_t f_stby[8] = {0x40, 0x40, 0xFE, 0x28, 0x75, 0x30, 0x08, 0x00};
    const uint8_t f_30[8]   = {0x40, 0x40, 0x1E, 0x18, 0x75, 0x30, 0x08, 0x00};
    CHECK(koleos_decode_passive(&t, 0x412u, f_off, 8));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_OFF);
    CHECK(koleos_decode_passive(&t, 0x412u, f_stby, 8));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_LIMITER);
    CHECK(koleos_decode_passive(&t, 0x412u, f_30, 8));
    CHECK(t.cruise_valid && t.cruise_mode == KOLEOS_CRUISE_LIMITER);

    /* Real-car SWC003.CSV: 0x459 B2 1.0 s ECO re-press pulse (0x50->0x60->0x50) jumps to P1 once */
    vehicle_telemetry_init(&t);
    koleos_auto_page_init(&ap);
    const uint8_t m_eco[5]     = {0x1F, 0xFE, 0x79, 0xC5, 0xE0};
    const uint8_t m_comfort[5] = {0x3F, 0xFE, 0x7A, 0xC5, 0xE0};
    const uint8_t b_eco_on[8]  = {0x38, 0x29, 0x50, 0xD0, 0x00, 0x00, 0x09, 0x40};
    const uint8_t b_eco_off[8] = {0x38, 0x29, 0x60, 0xD0, 0x00, 0x00, 0x09, 0x40};
    CHECK(koleos_decode_passive(&t, 0x45Au, m_eco, 5));
    CHECK(koleos_decode_passive(&t, 0x459u, b_eco_on, 8));
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 1000u) == -1);
    /* ECO button re-pressed while already in ECO: 0x50->0x60 triggers P1 immediately */
    CHECK(koleos_decode_passive(&t, 0x459u, b_eco_off, 8));
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 1100u) == 0);
    /* Trailing edge 0x60->0x50 1.0 s later must NOT re-trigger */
    CHECK(koleos_decode_passive(&t, 0x459u, b_eco_on, 8));
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 2100u) == -1);
    /* Switching to COMFORT still jumps to P1 via 0x45A; subsequent 0x459 drop ignored */
    CHECK(koleos_decode_passive(&t, 0x45Au, m_comfort, 5));
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 2200u) == 0);
    CHECK(koleos_decode_passive(&t, 0x459u, b_eco_off, 8));
    CHECK(koleos_auto_page_step(&ap, &t, false, false, true, 2300u) == -1);
}

static void test_ble_remote_logic(void)
{
    koleos_remote_action_t act;
    koleos_tl_packet_t tl_pkt;

    /* 1. GATT RX page-command parser & TL non-collision */
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"NEXT", 4, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);
    CHECK(strcmp(koleos_remote_action_label(&act), "NEXT_PAGE") == 0);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"  prev\r\n", 8, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"p", 1, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"HOME", 4, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"h", 1, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"P1", 2, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_GOTO_PAGE && act.page_idx == 0);
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"p8", 2, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_GOTO_PAGE && act.page_idx == 7);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"PAGE:4", 6, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_GOTO_PAGE && act.page_idx == 3);
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"page=prev", 9, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"CMD:PG+", 7, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"{\"page\":\"next\"}", 15, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"{\"cmd\": \"home\"}", 15, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);
    CHECK(koleos_remote_parse_rx_cmd((const uint8_t *)"{\"page\": 7}", 11, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_GOTO_PAGE && act.page_idx == 6);

    /* Reject invalid pages / TL tokens; TL parser still accepts "N", "R:5", "G" */
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"P0", 2, &act));
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"P9", 2, &act));
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"{\"page\":9}", 10, &act));
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"N", 1, &act));
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"R:5", 3, &act));
    CHECK(!koleos_remote_parse_rx_cmd((const uint8_t *)"G", 1, &act));
    CHECK(koleos_tl_parse_packet((const uint8_t *)"N", 1, &tl_pkt) && tl_pkt.light == KOLEOS_TL_LIGHT_NONE);
    CHECK(koleos_tl_parse_packet((const uint8_t *)"R:5", 3, &tl_pkt) && tl_pkt.light == KOLEOS_TL_LIGHT_RED);
    CHECK(koleos_tl_parse_packet((const uint8_t *)"G", 1, &tl_pkt) && tl_pkt.light == KOLEOS_TL_LIGHT_GREEN);

    /* 2. Composite HID Report Map (Keyboard ID1, Consumer bitfield ID2, Consumer arr ID3, Mouse ID4, Digitizer ID5) */
    static const uint8_t hid_desc[] = {
        /* Report ID 1: Standard 8-byte Boot Keyboard */
        0x05, 0x01,       /* Usage Page (Generic Desktop) */
        0x09, 0x06,       /* Usage (Keyboard) */
        0xA1, 0x01,       /* Collection (Application) */
        0x85, 0x01,       /*   Report ID (1) */
        0x05, 0x07,       /*   Usage Page (Keyboard/Keypad) */
        0x19, 0xE0,       /*   Usage Minimum (Left Control) */
        0x29, 0xE7,       /*   Usage Maximum (Right GUI) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x25, 0x01,       /*   Logical Maximum (1) */
        0x75, 0x01,       /*   Report Size (1) */
        0x95, 0x08,       /*   Report Count (8) */
        0x81, 0x02,       /*   Input (Data,Var,Abs) */
        0x95, 0x01,       /*   Report Count (1) */
        0x75, 0x08,       /*   Report Size (8) */
        0x81, 0x01,       /*   Input (Const) */
        0x95, 0x06,       /*   Report Count (6) */
        0x75, 0x08,       /*   Report Size (8) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x25, 0xFF,       /*   Logical Maximum (255) */
        0x19, 0x00,       /*   Usage Minimum (0) */
        0x29, 0xFF,       /*   Usage Maximum (255) */
        0x81, 0x00,       /*   Input (Data,Array) */
        0xC0,             /* End Collection */

        /* Report ID 2: Consumer Control 8-bit bitfield (Vol+, Vol-, Next, Prev, PlayPause + 3 pad) */
        0x05, 0x0C,       /* Usage Page (Consumer) */
        0x09, 0x01,       /* Usage (Consumer Control) */
        0xA1, 0x01,       /* Collection (Application) */
        0x85, 0x02,       /*   Report ID (2) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x25, 0x01,       /*   Logical Maximum (1) */
        0x75, 0x01,       /*   Report Size (1) */
        0x95, 0x05,       /*   Report Count (5) */
        0x09, 0xE9,       /*   Usage (Volume Increment) */
        0x09, 0xEA,       /*   Usage (Volume Decrement) */
        0x09, 0xB5,       /*   Usage (Scan Next Track) */
        0x09, 0xB6,       /*   Usage (Scan Previous Track) */
        0x09, 0xCD,       /*   Usage (Play/Pause) */
        0x81, 0x02,       /*   Input (Data,Var,Abs) */
        0x95, 0x03,       /*   Report Count (3) */
        0x81, 0x01,       /*   Input (Const) */
        0xC0,             /* End Collection */

        /* Report ID 3: Consumer Control 16-bit array (1 slot) */
        0x05, 0x0C,       /* Usage Page (Consumer) */
        0x09, 0x01,       /* Usage (Consumer Control) */
        0xA1, 0x01,       /* Collection (Application) */
        0x85, 0x03,       /*   Report ID (3) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x26, 0xFF, 0x03, /*   Logical Maximum (1023) */
        0x19, 0x00,       /*   Usage Minimum (0) */
        0x2A, 0xFF, 0x03, /*   Usage Maximum (1023) */
        0x75, 0x10,       /*   Report Size (16) */
        0x95, 0x01,       /*   Report Count (1) */
        0x81, 0x00,       /*   Input (Data,Array) */
        0xC0,             /* End Collection */

        /* Report ID 4: Relative Mouse (3 buttons + 5 pad + X + Y + Wheel) */
        0x05, 0x01,       /* Usage Page (Generic Desktop) */
        0x09, 0x02,       /* Usage (Mouse) */
        0xA1, 0x01,       /* Collection (Application) */
        0x85, 0x04,       /*   Report ID (4) */
        0x05, 0x09,       /*   Usage Page (Button) */
        0x19, 0x01,       /*   Usage Minimum (1) */
        0x29, 0x03,       /*   Usage Maximum (3) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x25, 0x01,       /*   Logical Maximum (1) */
        0x75, 0x01,       /*   Report Size (1) */
        0x95, 0x03,       /*   Report Count (3) */
        0x81, 0x02,       /*   Input (Data,Var,Abs) */
        0x95, 0x05,       /*   Report Count (5) */
        0x81, 0x01,       /*   Input (Const) */
        0x05, 0x01,       /*   Usage Page (Generic Desktop) */
        0x09, 0x30,       /*   Usage (X) */
        0x09, 0x31,       /*   Usage (Y) */
        0x09, 0x38,       /*   Usage (Wheel) */
        0x15, 0x81,       /*   Logical Minimum (-127) */
        0x25, 0x7F,       /*   Logical Maximum (127) */
        0x75, 0x08,       /*   Report Size (8) */
        0x95, 0x03,       /*   Report Count (3) */
        0x81, 0x06,       /*   Input (Data,Var,Rel) */
        0xC0,             /* End Collection */

        /* Report ID 5: Digitizer Touch Screen (Tip Switch + 7 pad + 16-bit Abs X, Y) */
        0x05, 0x0D,       /* Usage Page (Digitizers) */
        0x09, 0x04,       /* Usage (Touch Screen) */
        0xA1, 0x01,       /* Collection (Application) */
        0x85, 0x05,       /*   Report ID (5) */
        0x09, 0x42,       /*   Usage (Tip Switch) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x25, 0x01,       /*   Logical Maximum (1) */
        0x75, 0x01,       /*   Report Size (1) */
        0x95, 0x01,       /*   Report Count (1) */
        0x81, 0x02,       /*   Input (Data,Var,Abs) */
        0x95, 0x07,       /*   Report Count (7) */
        0x81, 0x01,       /*   Input (Const) */
        0x05, 0x01,       /*   Usage Page (Generic Desktop) */
        0x09, 0x30,       /*   Usage (X) */
        0x09, 0x31,       /*   Usage (Y) */
        0x15, 0x00,       /*   Logical Minimum (0) */
        0x26, 0xE8, 0x03, /*   Logical Maximum (1000) */
        0x75, 0x10,       /*   Report Size (16) */
        0x95, 0x02,       /*   Report Count (2) */
        0x81, 0x02,       /*   Input (Data,Var,Abs) */
        0xC0              /* End Collection */
    };

    koleos_hid_map_t map;
    CHECK(koleos_hid_parse_report_map(hid_desc, sizeof(hid_desc), &map));
    CHECK(map.valid && map.count == 5);
    CHECK(map.entries[0].kind == KOLEOS_HID_KIND_KEYBOARD && map.entries[0].report_id == 1);
    CHECK(map.entries[1].kind == KOLEOS_HID_KIND_CONSUMER && map.entries[1].consumer_is_bitfield);
    CHECK(map.entries[2].kind == KOLEOS_HID_KIND_CONSUMER && !map.entries[2].consumer_is_bitfield);
    CHECK(map.entries[3].kind == KOLEOS_HID_KIND_MOUSE_REL && map.entries[3].mouse_has_wheel);
    CHECK(map.entries[4].kind == KOLEOS_HID_KIND_DIGITIZER_ABS && map.entries[4].dig_has_tip);

    koleos_remote_state_t st;
    koleos_remote_init(&st);

    /* Consumer bitfield (ID 2): Vol+ (bit 0) short press -> fires NEXT_PAGE on release */
    uint8_t c_vol_up[] = {0x01};
    uint8_t c_rel[] = {0x00};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_vol_up, 1, 1000u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 2, c_rel, 1, 1120u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    /* Debounce: Prev track (bit 3) press + release within 50 ms of last_emit -> suppressed */
    uint8_t c_prev[] = {0x08};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_prev, 1, 1140u, &act));
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_rel, 1, 1170u, &act));

    /* Prev track after debounce fires PREV_PAGE on release */
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_prev, 1, 1300u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 2, c_rel, 1, 1450u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);

    /* Long press >= 650 ms fires HOME_P1 in tick and does NOT double-fire on release */
    uint8_t c_next[] = {0x04};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_next, 1, 2000u, &act));
    CHECK(!koleos_remote_tick(&st, 2600u, &act));
    CHECK(koleos_remote_tick(&st, 2660u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_rel, 1, 2800u, &act));

    /* Play/Pause (bit 4) fires HOME_P1 immediately on press */
    uint8_t c_play[] = {0x10};
    CHECK(koleos_remote_on_hid_report(&st, &map, 2, c_play, 1, 3000u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);
    CHECK(!koleos_remote_on_hid_report(&st, &map, 2, c_rel, 1, 3100u, &act));

    /* Consumer 16-bit array (ID 3): Scan Previous Track 0x00B6 */
    uint8_t c16_prev[] = {0xB6, 0x00};
    uint8_t c16_rel[] = {0x00, 0x00};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 3, c16_prev, 2, 3300u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 3, c16_rel, 2, 3420u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);

    /* Keyboard (ID 1): Right Arrow 0x4F on release, '5' (0x22) immediate P5, Enter (0x28) immediate HOME */
    uint8_t kb_right[8] = {0, 0, 0x4F, 0, 0, 0, 0, 0};
    uint8_t kb_rel[8]   = {0};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 1, kb_right, 8, 3600u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 1, kb_rel, 8, 3700u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    uint8_t kb_five[8] = {0, 0, 0x22, 0, 0, 0, 0, 0};
    CHECK(koleos_remote_on_hid_report(&st, &map, 1, kb_five, 8, 3900u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_GOTO_PAGE && act.page_idx == 4);
    CHECK(!koleos_remote_on_hid_report(&st, &map, 1, kb_rel, 8, 4000u, &act));

    /* Relative Mouse (ID 4): wheel down (-1) -> NEXT, wheel up (+1) -> PREV, swipe up (dy = -30) -> NEXT */
    uint8_t m_wdown[4] = {0x00, 0x00, 0x00, 0xFF}; /* btns=0, dx=0, dy=0, w=-1 */
    CHECK(koleos_remote_on_hid_report(&st, &map, 4, m_wdown, 4, 4200u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    uint8_t m_wup[4] = {0x00, 0x00, 0x00, 0x01};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 4, m_wup, 4, 4300u, &act)); /* cooldown < 320 ms */
    CHECK(koleos_remote_on_hid_report(&st, &map, 4, m_wup, 4, 4600u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_PREV_PAGE);

    uint8_t m_up1[4] = {0x01, 0x00, (uint8_t)-14, 0x00};
    uint8_t m_up2[4] = {0x01, 0x00, (uint8_t)-16, 0x00};
    CHECK(!koleos_remote_on_hid_report(&st, &map, 4, m_up1, 4, 5000u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 4, m_up2, 4, 5020u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    /* Digitizer Touch (ID 5): touch at (500, 700), drag up to (500, 450), release -> NEXT_PAGE */
    uint8_t d_down[5] = {0x01, 0xF4, 0x01, 0xBC, 0x02}; /* tip=1, x=500, y=700 */
    uint8_t d_move[5] = {0x01, 0xF4, 0x01, 0xC2, 0x01}; /* tip=1, x=500, y=450 */
    uint8_t d_up[5]   = {0x00, 0xF4, 0x01, 0xC2, 0x01}; /* tip=0 */
    CHECK(!koleos_remote_on_hid_report(&st, &map, 5, d_down, 5, 5500u, &act));
    CHECK(!koleos_remote_on_hid_report(&st, &map, 5, d_move, 5, 5550u, &act));
    CHECK(koleos_remote_on_hid_report(&st, &map, 5, d_up, 5, 5600u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    /* Heuristic fallback when map is NULL: 2-byte Consumer LE & 8-byte Boot Keyboard */
    koleos_remote_init(&st);
    uint8_t fb_next[2] = {0xB5, 0x00};
    uint8_t fb_zero[2] = {0x00, 0x00};
    CHECK(!koleos_remote_on_hid_report(&st, NULL, 0, fb_next, 2, 100u, &act));
    CHECK(koleos_remote_on_hid_report(&st, NULL, 0, fb_zero, 2, 220u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE);

    uint8_t fb_esc[8] = {0, 0, 0x29, 0, 0, 0, 0, 0};
    CHECK(koleos_remote_on_hid_report(&st, NULL, 0, fb_esc, 8, 400u, &act));
    CHECK(act.type == KOLEOS_REMOTE_ACT_HOME_P1);
}

static void test_lte_logic(void)
{
    /* Line framer: CRLF, chunking, empty lines, and overflow recovery */
    koleos_lte_line_buf_t lb;
    koleos_lte_line_init(&lb);
    char line[KOLEOS_LTE_LINE_MAX];
    size_t line_len = 0u;
    const char *sample = "\r\n{\"t\":\"lte\",\"csq\":24,\"reg\":1,\"mqtt\":1,\"qlen\":3}\r\n";
    bool got = false;
    for (size_t i = 0; sample[i] != '\0'; ++i) {
        if (koleos_lte_line_push(&lb, sample[i], line, sizeof(line), &line_len)) {
            got = true;
            break;
        }
    }
    CHECK(got);
    CHECK(strcmp(line, "{\"t\":\"lte\",\"csq\":24,\"reg\":1,\"mqtt\":1,\"qlen\":3}") == 0);

    /* Overflow drops oversized line cleanly and recovers on next newline */
    for (size_t i = 0; i < KOLEOS_LTE_LINE_MAX + 32u; ++i) {
        CHECK(!koleos_lte_line_push(&lb, 'x', line, sizeof(line), &line_len));
    }
    CHECK(!koleos_lte_line_push(&lb, '\n', line, sizeof(line), &line_len));
    const char *ok_after = "{\"t\":\"lte\",\"csq\":18}\n";
    got = false;
    for (size_t i = 0; ok_after[i] != '\0'; ++i) {
        if (koleos_lte_line_push(&lb, ok_after[i], line, sizeof(line), &line_len)) {
            got = true;
        }
    }
    CHECK(got);
    CHECK(strcmp(line, "{\"t\":\"lte\",\"csq\":18}") == 0);

    /* Parse LTE frame */
    koleos_lte_rx_t rx;
    const char *lte_json = "{\"t\":\"lte\",\"csq\":24,\"reg\":1,\"mqtt\":1,\"qlen\":3}";
    CHECK(koleos_lte_parse_line(lte_json, strlen(lte_json), 1000u, &rx));
    CHECK(rx.type == KOLEOS_LTE_RX_LTE);
    CHECK(rx.lte.csq == 24);
    CHECK(rx.lte.reg && rx.lte.mqtt && rx.lte.qlen == 3u);

    /* Parse GPS BDS frame + ISO UTC -> CST-8 conversion */
    const char *gps_json =
        "{\"t\":\"gps\",\"fix\":1,\"src\":\"bds\",\"lat\":31.230416,\"lon\":121.473701,"
        "\"spd\":75.2,\"alt\":12.4,\"hdg\":180.5,\"sat\":9,\"utc\":\"2026-12-31T20:15:30Z\"}";
    CHECK(koleos_lte_parse_line(gps_json, strlen(gps_json), 2000u, &rx));
    CHECK(rx.type == KOLEOS_LTE_RX_GPS);
    CHECK(rx.gps.fix && rx.gps.src == KOLEOS_GPS_SRC_BDS);
    CHECK(rx.gps.lat_valid && fabs(rx.gps.lat - 31.230416) < 1e-6);
    CHECK(rx.gps.lon_valid && fabs(rx.gps.lon - 121.473701) < 1e-6);
    CHECK(rx.gps.sat == 9u);
    CHECK(rx.gps.local_dt_valid);
    CHECK(rx.gps.local_dt.year == 2027);
    CHECK(rx.gps.local_dt.month == 1);
    CHECK(rx.gps.local_dt.day == 1);
    CHECK(rx.gps.local_dt.hour == 4);
    CHECK(rx.gps.local_dt.min == 15);
    CHECK(rx.gps.local_dt.sec == 30);
    CHECK(rx.gps.local_dt.dotw == 5); /* 2027-01-01 is Friday */

    /* Leap-year rollover: 2024-02-28T20:00:00Z -> 2024-02-29 04:00:00 CST-8 */
    koleos_lte_datetime_t dt;
    CHECK(koleos_lte_parse_iso_utc_to_local("2024-02-28T20:00:00Z", 8, &dt));
    CHECK(dt.year == 2024 && dt.month == 2 && dt.day == 29 && dt.hour == 4);

    /* Reject (0,0) as valid fix */
    const char *zero_gps = "{\"t\":\"gps\",\"fix\":1,\"src\":\"bds\",\"lat\":0.0,\"lon\":0.0,\"utc\":null}";
    CHECK(koleos_lte_parse_line(zero_gps, strlen(zero_gps), 2500u, &rx));
    CHECK(!rx.gps.fix && !rx.gps.lat_valid && !rx.gps.lon_valid && !rx.gps.utc_valid);

    /* Format telemetry: confirm internal RR(2)/RL(3) remap to protocol [FL, FR, RL, RR] */
    vehicle_telemetry_t t;
    vehicle_telemetry_init(&t);
    t.speed_kmh.valid = true; t.speed_kmh.value = 76.5f;
    t.rpm.valid = true; t.rpm.value = 2150.0f;
    t.gear_valid = true; t.gear = KOLEOS_GEAR_D;
    t.coolant_c.valid = true; t.coolant_c.value = 90.0f;
    t.cvt_oil_c.valid = true; t.cvt_oil_c.value = 88.0f;
    t.module_voltage_v.valid = true; t.module_voltage_v.value = 14.10f;
    t.battery_soc_pct.valid = true; t.battery_soc_pct.value = 84.0f;
    t.odometer_km.valid = true; t.odometer_km.value = 48210u;
    t.steer_deg.valid = true; t.steer_deg.value = 12.5f;
    t.imu_valid = true; t.lat_g = 0.28f; t.lon_g = -0.15f;
    t.passive_tpms_us = 1000u;
    t.tire[KOLEOS_TIRE_FL] = (koleos_tire_t){.online = true, .pressure_valid = true, .temp_valid = true, .pressure_bar = 2.31f, .temp_c = 30.0f, .status = 0};
    t.tire[KOLEOS_TIRE_FR] = (koleos_tire_t){.online = true, .pressure_valid = true, .temp_valid = true, .pressure_bar = 2.32f, .temp_c = 31.0f, .status = 0};
    t.tire[KOLEOS_TIRE_RL] = (koleos_tire_t){.online = true, .pressure_valid = true, .temp_valid = true, .pressure_bar = 2.33f, .temp_c = 32.0f, .status = 0};
    t.tire[KOLEOS_TIRE_RR] = (koleos_tire_t){.online = false, .pressure_valid = false, .temp_valid = false, .status = 1};

    koleos_fuel_view_t fv = {
        .show_numeric = true, .liters = 42.0f, .percent = 72.4f, .level = KOLEOS_FUEL_OK
    };
    char tx[KOLEOS_LTE_TX_BUF_MAX];
    int n = koleos_lte_format_tel(tx, sizeof(tx), 102u, &t, &fv, 85);
    CHECK(n > 0 && tx[n - 1] == '\n');
    CHECK(strstr(tx, "\"tpms_bar\":[2.31,2.32,2.33,null]") != NULL);
    CHECK(strstr(tx, "\"tpms_c\":[30,31,32,null]") != NULL);
    CHECK(strstr(tx, "\"tpms_st\":[0,0,0,1]") != NULL);
    CHECK(strstr(tx, "\"gear\":\"D\"") != NULL);
    CHECK(strstr(tx, "\"dev_bat\":85") != NULL);

    /* Trip end, alert, and power mode frames */
    t.max_coolant_valid = true; t.max_coolant_c = 95.0f;
    t.max_cvt_valid = true; t.max_cvt_c = 102.0f;
    n = koleos_lte_format_trip_end(tx, sizeof(tx), 104u, &t);
    CHECK(n > 0 && strstr(tx, "\"k\":\"trip_end\"") != NULL);
    CHECK(strstr(tx, "\"max_clt\":95") != NULL && strstr(tx, "\"max_cvt\":102") != NULL);
    n = koleos_lte_format_alert(tx, sizeof(tx), 105u, KOLEOS_LTE_ALERT_CVT_HOT, true, 106.0f);
    CHECK(n > 0 && strstr(tx, "\"code\":\"CVT_HOT\"") != NULL);
    n = koleos_lte_format_pwr(tx, sizeof(tx), true);
    CHECK(n > 0 && strcmp(tx, "{\"t\":\"pwr\",\"mode\":\"park\"}\n") == 0);

    /* Edge-triggered alerts with hysteresis */
    koleos_lte_alert_tracker_t tr;
    koleos_lte_alerts_init(&tr);
    koleos_lte_alert_event_t evts[KOLEOS_LTE_ALERT_COUNT];

    /* RR offline fires TPMS_OFFLINE once */
    size_t ec = koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT);
    CHECK(ec == 1u && evts[0].code == KOLEOS_LTE_ALERT_TPMS_OFFLINE);
    CHECK(koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT) == 0u);

    /* CVT >= 105 triggers once, stays latched at 102, clears at 99, re-triggers at 106 */
    t.cvt_oil_c.value = 105.0f;
    ec = koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT);
    CHECK(ec == 1u && evts[0].code == KOLEOS_LTE_ALERT_CVT_HOT);
    t.cvt_oil_c.value = 102.0f;
    CHECK(koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT) == 0u);
    t.cvt_oil_c.value = 99.0f;
    CHECK(koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT) == 0u);
    t.cvt_oil_c.value = 106.0f;
    ec = koleos_lte_alerts_check(&tr, &t, &fv, evts, KOLEOS_LTE_ALERT_COUNT);
    CHECK(ec == 1u && evts[0].code == KOLEOS_LTE_ALERT_CVT_HOT);
}

int main(void)
{
    test_passive_decoders();
    test_uds_isotp();
    test_multi_ecu_arbitration();
    test_fuel_filter();
    test_fsm();
    test_demo_generator();
    test_imu_raw_scale();
    test_imu_tare_and_ema();
    test_imu_peaks_and_clamp();
    test_imu_attitude_calibration();
    test_imu_demo_trajectory();
    test_demo_peak_reset_request();
    test_ota_logic();
    test_ota_scan_helpers();
    test_axp2101_decode_and_format();
    test_axp2101_power_policy();
    test_theme_and_brightness_decoders();
    test_companion_and_boot();
    test_daily_driving_stats();
    test_ota_time_sync_helpers();
    test_traffic_light_preemption();
    test_ota_sd_helpers();
    test_real_car_can001_log();
    test_real_car_can002_log();
    test_real_car_can005_log();
    test_manual_shift_and_auto_pages();
    test_ble_remote_logic();
    test_lte_logic();
    printf("koleos host tests: %d passed, %d failed\n", g_passes, g_fails);
    return g_fails ? 1 : 0;
}
