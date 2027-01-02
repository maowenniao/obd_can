#include "koleos_ui.h"
#include "koleos_ponyo_img.h"
#include "koleos_suv_img.h"

#include "axp2101_decode.h"
#include "koleos_ble.h"
#include "koleos_board.h"
#include "koleos_companion.h"
#include "koleos_demo.h"
#include "koleos_fuel.h"
#include "koleos_imu.h"
#include "koleos_imu_math.h"
#include "koleos_ota.h"
#include "koleos_protocol.h"

#include "lvgl.h"
#include "sdkconfig.h"

LV_FONT_DECLARE(koleos_font_speed_128)

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define COL_BG       lv_color_hex(0x000000)
#define COL_CARD     lv_color_hex(0x0D1117)
#define COL_OK       lv_color_hex(0x18D97A)
#define COL_INFO     lv_color_hex(0x38BDF8)
#define COL_SEC      lv_color_hex(0x8E9299)
#define COL_AMBER    lv_color_hex(0xF59E0B)
#define COL_RED      lv_color_hex(0xFF3B30)
#define COL_WHITE    lv_color_hex(0xFFFFFF)
#define COL_RPM_BG   lv_color_hex(0x1F2937)
#define COL_FUEL_BG  lv_color_hex(0x1E293B)
#define COL_TRACK    lv_color_hex(0x1F2937)
#define COL_SPD_GREEN  lv_color_hex(0x18D97A)
#define COL_SPD_BLUE   lv_color_hex(0x2F6BFF)
#define COL_SPD_YELLOW lv_color_hex(0xF5D000)
#define COL_SPD_RED    lv_color_hex(0xFF3B30)

#define CVT_ALERT_C     105.0f
#define COOLANT_WARN_C   98.0f
#define COOLANT_CRIT_C  105.0f
#define TPMS_LOW_BAR      2.0f
#define TPMS_HIGH_BAR     3.0f
#define TPMS_HOT_C       75.0f
#define FUEL_AMBER_PCT     18.0f
#define OVERSPEED_ON_KMH  122.0f
#define OVERSPEED_OFF_KMH 120.0f

typedef struct {
    lv_color_t accent;
    lv_color_t card_bg;
    lv_color_t track;
    lv_color_t fuel_bg;
    lv_color_t spd_low;
    lv_color_t spd_mid;
    lv_color_t spd_high;
    lv_color_t spd_red;
} koleos_theme_t;

/* Complete harmonized 5-color palettes (1 Green, 2 Red, 3 Blue, 4 Purple, 5 Gold).
 * Style (0x2BE/0x503 or 0x45A) drives layout geometry; Color (0x529 or 0x45A)
 * drives the cohesive accent, card background, tracks, and speed/RPM arc ramp. */
static koleos_theme_t resolve_theme(const vehicle_telemetry_t *t)
{
    uint8_t color_idx = koleos_resolve_p1_color(t);
    koleos_theme_t th;

    switch (color_idx) {
    case 1u: /* 1: Green (ECO) */
        th.accent   = lv_color_hex(0x8FD929u);
        th.card_bg  = lv_color_hex(0x091408u);
        th.track    = lv_color_hex(0x192917u);
        th.fuel_bg  = lv_color_hex(0x162814u);
        th.spd_low  = lv_color_hex(0x8FD929u);
        th.spd_mid  = lv_color_hex(0x22C55Eu);
        th.spd_high = lv_color_hex(0xEAB308u);
        th.spd_red  = lv_color_hex(0xFF3B30u);
        break;
    case 2u: /* 2: Red (SPORT) */
        th.accent   = lv_color_hex(0xF43F3Eu);
        th.card_bg  = lv_color_hex(0x170C0Cu);
        th.track    = lv_color_hex(0x2E1818u);
        th.fuel_bg  = lv_color_hex(0x2A1616u);
        th.spd_low  = lv_color_hex(0xF59E0Bu);
        th.spd_mid  = lv_color_hex(0xF97316u);
        th.spd_high = lv_color_hex(0xF43F3Eu);
        th.spd_red  = lv_color_hex(0xFF3B30u);
        break;
    case 4u: /* 4: Purple (PERSO / NORMAL) */
        th.accent   = lv_color_hex(0xC44DFFu);
        th.card_bg  = lv_color_hex(0x110D19u);
        th.track    = lv_color_hex(0x231D30u);
        th.fuel_bg  = lv_color_hex(0x201A2Cu);
        th.spd_low  = lv_color_hex(0x38BDF8u);
        th.spd_mid  = lv_color_hex(0x818CF8u);
        th.spd_high = lv_color_hex(0xF5D000u);
        th.spd_red  = lv_color_hex(0xFF3B30u);
        break;
    case 5u: /* 5: Gold (NEUTRAL) */
        th.accent   = lv_color_hex(0xE2C04Fu);
        th.card_bg  = lv_color_hex(0x151209u);
        th.track    = lv_color_hex(0x2B2514u);
        th.fuel_bg  = lv_color_hex(0x272112u);
        th.spd_low  = lv_color_hex(0xE2C04Fu);
        th.spd_mid  = lv_color_hex(0xF59E0Bu);
        th.spd_high = lv_color_hex(0xF97316u);
        th.spd_red  = lv_color_hex(0xFF3B30u);
        break;
    case 3u: /* 3: Blue (COMFORT) */
    default:
        th.accent   = lv_color_hex(0x2E9BFFu);
        th.card_bg  = lv_color_hex(0x0D1117u);
        th.track    = lv_color_hex(0x1F2937u);
        th.fuel_bg  = lv_color_hex(0x1E293Bu);
        th.spd_low  = lv_color_hex(0x18D97Au);
        th.spd_mid  = lv_color_hex(0x2E9BFFu);
        th.spd_high = lv_color_hex(0xF5D000u);
        th.spd_red  = lv_color_hex(0xFF3B30u);
        break;
    }

    return th;
}

static koleos_theme_t s_theme;
static uint32_t s_last_theme_key = 0xFFFFFFFFu;
static uint32_t s_last_skin = 0xFFFFFFFFu;
static float s_disp_bri = -1.0f;
static int s_last_bri_sent = -1;

#define KOLEOS_PAGE_COUNT 8

static lv_obj_t *s_root;
static lv_obj_t *s_tv;
static lv_obj_t *s_pages[KOLEOS_PAGE_COUNT];
static lv_obj_t *s_dots[KOLEOS_PAGE_COUNT];
static lv_obj_t *s_summary;
static lv_obj_t *s_summary_bg;
static lv_obj_t *s_fade;
static lv_obj_t *s_fade_logo;
static lv_obj_t *s_fade_title;
static lv_obj_t *s_fade_sub;
static uint8_t s_fade_scale_pct = 100u;
static uint8_t s_fade_logo_opa = 0u;
static lv_obj_t *s_overspeed_glow;
static lv_obj_t *s_overspeed_ring;
static bool s_overspeed_active;
static lv_obj_t *s_alert;
static lv_obj_t *s_fuel_alert;
static lv_obj_t *s_fuel_alert_lbl;
static int s_page;

static lv_obj_t *s_rpm_arc;
static lv_obj_t *s_fuel_arc;
static lv_obj_t *s_inner_ring;
static lv_obj_t *s_status;
static lv_obj_t *s_speed;
static lv_obj_t *s_speed_unit;
static lv_obj_t *s_gear_box;
static lv_obj_t *s_gear;
static lv_obj_t *s_cool_val;
static lv_obj_t *s_cool_cap;
static lv_obj_t *s_fuel_val;
static lv_obj_t *s_fuel_cap;
static lv_obj_t *s_p1_extra_val;
static lv_obj_t *s_p1_extra_cap;
static lv_obj_t *s_p1_bar;
static lv_obj_t *s_p1_bar_zero;
static lv_obj_t *s_p1_bar_cap;
static lv_obj_t *s_footer;
static lv_obj_t *s_warn_brake;
static lv_obj_t *s_warn_seatbelt;
static lv_obj_t *s_warn_epb;
static lv_obj_t *s_warn_cruise;
static lv_obj_t *s_warn_cruise_lbl;
static koleos_cruise_mode_t s_cruise_ui_mode = KOLEOS_CRUISE_OFF;
static lv_obj_t *s_warn_start_stop;
static lv_obj_t *s_warn_start_stop_lbl;
static bool s_start_stop_ui_off;
static lv_obj_t *s_turn_left;
static lv_obj_t *s_turn_right;

static lv_obj_t *s_car_img;
static lv_obj_t *s_tire_card[4];
static lv_obj_t *s_tire_name[4];
static lv_obj_t *s_tire_press[4];
static lv_obj_t *s_tire_temp[4];
static lv_obj_t *s_tpms_status;

static lv_obj_t *s_att_meter;
static lv_meter_scale_t *s_att_scale;
static lv_obj_t *s_cross_h;
static lv_obj_t *s_cross_v;
static lv_point_t s_cross_h_pts[2];
static lv_point_t s_cross_v_pts[2];
static lv_obj_t *s_pitch_lbl;
static lv_obj_t *s_roll_lbl;
static lv_obj_t *s_steer_arc;
static lv_obj_t *s_steer_val;
static lv_obj_t *s_batt_card;
static lv_obj_t *s_batt_line;
static lv_obj_t *s_dev_batt;
static lv_obj_t *s_cvt_card;
static lv_obj_t *s_cvt_line;
static lv_obj_t *s_cvt_spd_line;
static lv_obj_t *s_att_zero;
static bool s_att_zero_flashing;
static uint32_t s_att_zero_flash_ms;

static lv_obj_t *s_sum_title;
static lv_obj_t *s_sum_cool;
static lv_obj_t *s_sum_cvt;
static lv_obj_t *s_sum_volt;

static lv_obj_t *s_gm_dial;
static lv_obj_t *s_gm_ball;
static lv_obj_t *s_gm_trail[7];
static lv_obj_t *s_gm_total;
static lv_obj_t *s_gm_lat;
static lv_obj_t *s_gm_lon;
static lv_obj_t *s_gm_peak;
static lv_obj_t *s_gm_zero;
static lv_obj_t *s_ota_ver;
static lv_obj_t *s_ota_badge;
static lv_obj_t *s_ota_status;
static lv_obj_t *s_ota_info;
static lv_obj_t *s_ota_ip;
static lv_obj_t *s_ota_bar;
static lv_obj_t *s_ota_pct;
static lv_obj_t *s_ota_src;
static lv_obj_t *s_ota_ap;
static lv_obj_t *s_ota_url;
static lv_obj_t *s_ota_stop;
static lv_obj_t *s_can_log_btn;
static lv_obj_t *s_can_log_info;
static lv_obj_t *s_ble_pair_btn;
static lv_obj_t *s_ble_clear_btn;
static lv_obj_t *s_ota_rtc_lbl;
static lv_obj_t *s_ota_rtc_val;
static float s_trail_lat[7];
static float s_trail_lon[7];
static int s_trail_n;
static float s_disp_lat;
static float s_disp_lon;
static lv_coord_t s_gm_ball_dx;
static lv_coord_t s_gm_ball_dy;
static bool s_gm_ball_placed;
static lv_coord_t s_gm_trail_dx[7];
static lv_coord_t s_gm_trail_dy[7];
static bool s_gm_trail_placed[7];
static float s_cross_pitch = 1.0e9f;
static float s_cross_roll = 1.0e9f;

static float s_disp_rpm;
static float s_disp_speed;
static float s_disp_cool;
static float s_disp_fuel_pct;
static float s_disp_pitch;
static float s_disp_roll;
static float s_disp_steer;
static uint32_t s_last_tap_ms;
static bool s_chime_armed = true;
static uint32_t s_last_wifi_stop_seq;
static bool s_last_ota_active;
static int s_last_ota_state = -1;

/* Feature #1: P5 G-force Ponyo companion & liquid water ball state */
static koleos_companion_t s_comp;
static koleos_fun_mode_t s_fun_mode = KOLEOS_FUN_BUDDY;
static uint32_t s_fun_last_ms;
static lv_obj_t *s_fun_title;
static lv_obj_t *s_fun_orb;
static lv_obj_t *s_fun_buddy_grp;
static lv_obj_t *s_fun_sea_bubble[3];
static lv_obj_t *s_fun_head;
static lv_obj_t *s_fun_zz;
static lv_obj_t *s_fun_hydro_grp;
static lv_obj_t *s_fun_wave_line;
static lv_point_t s_fun_wave_pts[17];
static lv_obj_t *s_fun_bubble[3];
static lv_obj_t *s_fun_badge;
static lv_obj_t *s_fun_mood;
static lv_obj_t *s_fun_hint;

/* P7: Daily Driving Duration & Mileage Statistics (7-day rolling view) */
static lv_obj_t *s_st_date;
static lv_obj_t *s_st_dist;
static lv_obj_t *s_st_time;
static lv_obj_t *s_st_avg;
static lv_obj_t *s_st_max;
static lv_obj_t *s_st_week;
static lv_obj_t *s_st_bar_btn[KOLEOS_STATS_DAYS];
static lv_obj_t *s_st_bar_fill[KOLEOS_STATS_DAYS];
static lv_obj_t *s_st_bar_lbl[KOLEOS_STATS_DAYS];
static lv_obj_t *s_st_mode_btn;
static lv_obj_t *s_st_reset_btn;
static int s_st_sel_idx = -1; /* -1 = always follow latest/today */
static bool s_st_metric_time; /* false = distance km, true = duration min */
static _Atomic bool s_st_reset_req;
static bool s_st_reset_armed;
static uint32_t s_st_reset_arm_ms;

static bool s_edge_drag_active;
static int s_edge_drag_page;
static lv_point_t s_edge_drag_pt;

/* P8: Manual Mode Shift Advisor (auto on M1..M8 / M, back to P1 on D) */
static koleos_auto_page_t s_auto_page;

/* Surface Dial / rotary controller 2-level navigation state */
typedef enum {
    DIAL_MODE_PAGE = 0,
    DIAL_MODE_FOCUS,
    DIAL_MODE_BRI,
} dial_mode_t;

#define DIAL_FOCUS_TIMEOUT_MS 6000u
#define DIAL_BRI_TIMEOUT_MS   5000u
#define DIAL_BRI_STEP_PCT     5
#define DIAL_MAX_FOCUS_ITEMS  16

static dial_mode_t s_dial_mode;
static int s_dial_focus_idx;
static uint32_t s_dial_expire_ms;
static uint32_t s_dial_pill_hide_ms;
static int s_dial_bri_override = -1; /* -1 = auto day/night, 15..100 = manual */
static lv_obj_t *s_dial_focused_obj;
static lv_obj_t *s_dial_pill;
static lv_obj_t *s_dial_pill_lbl;
static void dial_exit_mode(void);
static void dial_show_pill(const char *txt, uint32_t now_ms, uint32_t ttl_ms);
static koleos_shift_hint_t s_p8_shift_hint = KOLEOS_SHIFT_NONE;
static lv_obj_t *s_p8_rpm_arc;
static lv_obj_t *s_p8_title;
static lv_obj_t *s_p8_banner;
static lv_obj_t *s_p8_banner_lbl;
static lv_obj_t *s_p8_gear_box;
static lv_obj_t *s_p8_gear;
static lv_obj_t *s_p8_spd_val;
static lv_obj_t *s_p8_trq_val;
static lv_obj_t *s_p8_rpm_val;
static lv_obj_t *s_p8_band_lbl;
static lv_obj_t *s_p8_ref_lbl;

static void build_p1(lv_obj_t *page);
static void build_p2(lv_obj_t *page);
static void build_p3(lv_obj_t *page);
static void build_p4(lv_obj_t *page);
static void build_p5(lv_obj_t *page);
static void build_p6(lv_obj_t *page);
static void build_p7(lv_obj_t *page);
static void build_p8(lv_obj_t *page);

/* Feature #5: 3.0 s Renault Nouvel'R boot welcome animation (procedural vector or SD boot.kba) */
static lv_obj_t *s_boot_bg;
static lv_obj_t *s_boot_ring;
static lv_obj_t *s_boot_logo;
static uint8_t s_boot_scale_pct = 68u;
static uint8_t s_boot_logo_opa = 255u;
static float s_boot_glint_pos = -1.0f;
static lv_obj_t *s_boot_title;
static lv_obj_t *s_boot_sub;
static lv_obj_t *s_boot_img;
static lv_img_dsc_t s_boot_img_dsc;
static koleos_boot_anim_t s_boot_anim;
static _Atomic bool s_boot_done;
static uint32_t s_boot_start_ms;

/* BLE traffic-light preemption overlay (highest Z-order on s_root) */
static lv_obj_t *s_tl_overlay;
static lv_obj_t *s_tl_title;
static lv_obj_t *s_tl_digit;
static lv_obj_t *s_tl_go;
static lv_obj_t *s_tl_sub;
static lv_obj_t *s_tl_pill;
static lv_obj_t *s_tl_pill_lbl;
static bool s_tl_prev_preempt;

static float damp(float cur, float tgt)
{
    return cur + (tgt - cur) * 0.28f;
}

static float damp_speed(float cur, float tgt)
{
    return cur + (tgt - cur) * 0.32f;
}

static lv_obj_t *btn_label(lv_obj_t *btn)
{
    return btn ? lv_obj_get_child(btn, 0) : NULL;
}

static void set_label_text(lv_obj_t *lbl, const char *text)
{
    const char *cur;
    if (lbl == NULL || text == NULL) {
        return;
    }
    cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, text) == 0) {
        return;
    }
    lv_label_set_text(lbl, text);
}

static void set_text_color(lv_obj_t *obj, lv_color_t color)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_get_style_text_color(obj, 0).full == color.full) {
        return;
    }
    lv_obj_set_style_text_color(obj, color, 0);
}

static void set_arc_color(lv_obj_t *arc, lv_color_t color)
{
    if (arc == NULL) {
        return;
    }
    if (lv_obj_get_style_arc_color(arc, LV_PART_INDICATOR).full == color.full) {
        return;
    }
    lv_obj_set_style_arc_color(arc, color, LV_PART_INDICATOR);
}

static lv_color_t rpm_arc_color_for_speed(float kmh)
{
    lv_color_t from;
    lv_color_t to;
    float t;

    if (!isfinite(kmh) || kmh <= 0.0f) {
        return s_theme.spd_low;
    }
    if (kmh >= 160.0f) {
        return s_theme.spd_red;
    }
    if (kmh < 80.0f) {
        from = s_theme.spd_low;
        to = s_theme.spd_mid;
        t = kmh / 80.0f;
    } else if (kmh < 120.0f) {
        from = s_theme.spd_mid;
        to = s_theme.spd_high;
        t = (kmh - 80.0f) / 40.0f;
    } else {
        from = s_theme.spd_high;
        to = s_theme.spd_red;
        t = (kmh - 120.0f) / 40.0f;
    }
    return lv_color_mix(to, from, (uint8_t)(t * 255.0f + 0.5f));
}

/* Smoothly tint the 128px speed numeral from crisp white at standstill into
 * the active theme's speed gradient so the numeral and RPM arc harmonize. */
static lv_color_t speed_text_color_for_speed(float kmh)
{
    if (!isfinite(kmh) || kmh <= 0.0f) {
        return COL_WHITE;
    }
    lv_color_t target = rpm_arc_color_for_speed(kmh);
    if (kmh < 20.0f) {
        return lv_color_mix(target, COL_WHITE, (uint8_t)((kmh / 20.0f) * 255.0f + 0.5f));
    }
    return target;
}

static void set_border_color(lv_obj_t *obj, lv_color_t color)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_get_style_border_color(obj, 0).full == color.full) {
        return;
    }
    lv_obj_set_style_border_color(obj, color, 0);
}

static void set_bg_color(lv_obj_t *obj, lv_color_t color)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_get_style_bg_color(obj, 0).full == color.full) {
        return;
    }
    lv_obj_set_style_bg_color(obj, color, 0);
}

static void set_bg_opa(lv_obj_t *obj, lv_opa_t opa)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_get_style_bg_opa(obj, 0) == opa) {
        return;
    }
    lv_obj_set_style_bg_opa(obj, opa, 0);
}

static void set_border_opa(lv_obj_t *obj, lv_opa_t opa)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_get_style_border_opa(obj, 0) == opa) {
        return;
    }
    lv_obj_set_style_border_opa(obj, opa, 0);
}

static void set_obj_hidden(lv_obj_t *obj, bool hidden)
{
    if (obj == NULL) {
        return;
    }
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) {
        return;
    }
    if (hidden) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

bool koleos_ui_input_busy(void)
{
    if (s_tv) {
        /* lv_obj_is_scrolling() is true only while the finger still owns the
         * drag. Tileview snap uses lv_obj_scroll_by(..., LV_ANIM_ON) after
         * release, which clears the indev scroll object before the ease-out
         * finishes. Treat an unfinished snap as busy so telemetry redraws
         * cannot stall the page animation. */
        if (lv_obj_is_scrolling(s_tv)) {
            return true;
        }
        lv_point_t scroll_end;
        lv_obj_get_scroll_end(s_tv, &scroll_end);
        if (scroll_end.x != lv_obj_get_scroll_x(s_tv) ||
            scroll_end.y != lv_obj_get_scroll_y(s_tv)) {
            return true;
        }
        lv_coord_t page_w = lv_obj_get_content_width(s_tv);
        lv_coord_t scroll_x = lv_obj_get_scroll_x(s_tv);
        if (page_w > 0) {
            lv_coord_t rem = scroll_x % page_w;
            if (rem < 0) {
                rem += page_w;
            }
            if (rem != 0) {
                return true;
            }
        }
    }
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER &&
            indev->proc.state == LV_INDEV_STATE_PRESSED) {
            return true;
        }
        indev = lv_indev_get_next(indev);
    }
    return false;
}

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, color, 0);
    lv_label_set_text(lbl, "--");
    return lbl;
}

static void style_plain(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, COL_BG, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *make_arc(lv_obj_t *parent, lv_coord_t size, uint16_t start, uint16_t end,
                          lv_color_t bg, lv_color_t fg, lv_coord_t width)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_set_size(arc, size, size);
    lv_obj_center(arc);
    lv_arc_set_bg_angles(arc, start, end);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, 0);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, bg, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, fg, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    return arc;
}

static void update_page_dots(void)
{
    for (int i = 0; i < KOLEOS_PAGE_COUNT; ++i) {
        if (!s_dots[i]) {
            continue;
        }
        lv_obj_set_style_bg_color(s_dots[i], i == s_page ? s_theme.accent : COL_SEC, 0);
        lv_obj_set_style_bg_opa(s_dots[i], i == s_page ? LV_OPA_COVER : LV_OPA_50, 0);
    }
}

/* Reposition/resize/toggle the reused P1 widgets ONLY when Style (ClusterSkin)
 * changes. Color-only changes never touch layout geometry. */
static void apply_p1_layout(uint32_t skin)
{
    if (!s_rpm_arc || !s_fuel_arc || !s_speed || !s_gear_box) {
        return;
    }

    switch ((koleos_cluster_skin_t)skin) {
    case KOLEOS_SKIN_ECO:
        /* Style 1 ECO: thin open RPM arc, bold bottom fuel arc, torque bar.
         * All lower text/bars stay clear of the fuel arc end-caps. */
        lv_arc_set_bg_angles(s_rpm_arc, 150, 30);
        lv_obj_set_style_arc_width(s_rpm_arc, 10, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_rpm_arc, 10, LV_PART_INDICATOR);
        set_obj_hidden(s_fuel_arc, false);
        lv_arc_set_bg_angles(s_fuel_arc, 48, 132);
        lv_obj_set_style_arc_width(s_fuel_arc, 14, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_fuel_arc, 14, LV_PART_INDICATOR);
        set_obj_hidden(s_inner_ring, true);
        lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -160);
        lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -56);
        if (s_speed_unit) {
            lv_obj_align(s_speed_unit, LV_ALIGN_CENTER, 0, 2);
        }
        lv_obj_set_size(s_gear_box, 78, 46);
        lv_obj_set_style_radius(s_gear_box, 14, 0);
        lv_obj_set_style_border_width(s_gear_box, 2, 0);
        lv_obj_align(s_gear_box, LV_ALIGN_CENTER, 0, 42);
        if (s_p1_bar) {
            set_obj_hidden(s_p1_bar, false);
            lv_bar_set_range(s_p1_bar, -80, 200);
            lv_bar_set_mode(s_p1_bar, LV_BAR_MODE_SYMMETRICAL);
            lv_obj_set_size(s_p1_bar, 120, 8);
            lv_obj_align(s_p1_bar, LV_ALIGN_CENTER, 0, 79);
        }
        if (s_p1_bar_zero) {
            set_obj_hidden(s_p1_bar_zero, false);
            /* Zero tick at 80/(80+200) of 120px bar (~34px from left -> -26px from center). */
            lv_obj_align(s_p1_bar_zero, LV_ALIGN_CENTER, -26, 79);
        }
        if (s_p1_bar_cap) {
            set_obj_hidden(s_p1_bar_cap, false);
            lv_obj_align(s_p1_bar_cap, LV_ALIGN_CENTER, 0, 92);
        }
        if (s_p1_extra_val && s_p1_extra_cap) {
            set_obj_hidden(s_p1_extra_val, false);
            set_obj_hidden(s_p1_extra_cap, false);
            lv_obj_set_style_text_font(s_p1_extra_val, &lv_font_montserrat_22, 0);
            lv_label_set_text(s_p1_extra_cap, "PEDAL");
            lv_obj_align(s_p1_extra_val, LV_ALIGN_CENTER, 0, -118);
            lv_obj_align(s_p1_extra_cap, LV_ALIGN_CENTER, 0, -138);
        }
        lv_obj_align(s_cool_val, LV_ALIGN_BOTTOM_LEFT, 74, -172);
        lv_obj_align(s_cool_cap, LV_ALIGN_BOTTOM_LEFT, 70, -152);
        lv_obj_align(s_fuel_val, LV_ALIGN_BOTTOM_RIGHT, -74, -172);
        lv_obj_align(s_fuel_cap, LV_ALIGN_BOTTOM_RIGHT, -70, -152);
        lv_obj_align(s_footer, LV_ALIGN_BOTTOM_MID, 0, -112);
        if (s_warn_brake) {
            lv_obj_align(s_warn_brake, LV_ALIGN_CENTER, -138, -79);
        }
        if (s_warn_seatbelt) {
            lv_obj_align(s_warn_seatbelt, LV_ALIGN_CENTER, 138, -79);
        }
        if (s_warn_epb) {
            lv_obj_align(s_warn_epb, LV_ALIGN_BOTTOM_MID, 0, -66);
        }
        if (s_warn_cruise) {
            lv_obj_align(s_warn_cruise, LV_ALIGN_BOTTOM_MID, -46, -66);
        }
        if (s_warn_start_stop) {
            lv_obj_align(s_warn_start_stop, LV_ALIGN_BOTTOM_MID, 46, -66);
        }
        if (s_turn_left) {
            lv_obj_align(s_turn_left, LV_ALIGN_CENTER, -138, -35);
        }
        if (s_turn_right) {
            lv_obj_align(s_turn_right, LV_ALIGN_CENTER, 138, -35);
        }
        if (s_alert) {
            lv_obj_align(s_alert, LV_ALIGN_CENTER, -138, 12);
        }
        if (s_fuel_alert) {
            lv_obj_align(s_fuel_alert, LV_ALIGN_CENTER, 138, 12);
        }
        break;

    case KOLEOS_SKIN_NORMAL:
        /* Style 3 NORMAL: digital dual-ring with RPM readout & pill gear badge. */
        lv_arc_set_bg_angles(s_rpm_arc, 130, 50);
        lv_obj_set_style_arc_width(s_rpm_arc, 14, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_rpm_arc, 14, LV_PART_INDICATOR);
        set_obj_hidden(s_fuel_arc, false);
        lv_arc_set_bg_angles(s_fuel_arc, 55, 125);
        lv_obj_set_style_arc_width(s_fuel_arc, 10, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_fuel_arc, 10, LV_PART_INDICATOR);
        set_obj_hidden(s_inner_ring, false);
        lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -152);
        lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -40);
        if (s_speed_unit) {
            lv_obj_align(s_speed_unit, LV_ALIGN_CENTER, 0, 26);
        }
        lv_obj_set_size(s_gear_box, 96, 50);
        lv_obj_set_style_radius(s_gear_box, 25, 0);
        lv_obj_set_style_border_width(s_gear_box, 2, 0);
        lv_obj_align(s_gear_box, LV_ALIGN_CENTER, 0, 72);
        set_obj_hidden(s_p1_bar, true);
        set_obj_hidden(s_p1_bar_zero, true);
        set_obj_hidden(s_p1_bar_cap, true);
        if (s_p1_extra_val && s_p1_extra_cap) {
            set_obj_hidden(s_p1_extra_val, false);
            set_obj_hidden(s_p1_extra_cap, false);
            lv_obj_set_style_text_font(s_p1_extra_val, &lv_font_montserrat_24, 0);
            lv_label_set_text(s_p1_extra_cap, "RPM");
            lv_obj_align(s_p1_extra_val, LV_ALIGN_CENTER, 0, -110);
            lv_obj_align(s_p1_extra_cap, LV_ALIGN_CENTER, 0, -130);
        }
        lv_obj_align(s_cool_val, LV_ALIGN_BOTTOM_LEFT, 78, -158);
        lv_obj_align(s_cool_cap, LV_ALIGN_BOTTOM_LEFT, 72, -134);
        lv_obj_align(s_fuel_val, LV_ALIGN_BOTTOM_RIGHT, -78, -158);
        lv_obj_align(s_fuel_cap, LV_ALIGN_BOTTOM_RIGHT, -72, -134);
        lv_obj_align(s_footer, LV_ALIGN_BOTTOM_MID, 0, -94);
        if (s_warn_brake) {
            lv_obj_align(s_warn_brake, LV_ALIGN_CENTER, -130, -63);
        }
        if (s_warn_seatbelt) {
            lv_obj_align(s_warn_seatbelt, LV_ALIGN_CENTER, 130, -63);
        }
        if (s_warn_epb) {
            lv_obj_align(s_warn_epb, LV_ALIGN_BOTTOM_MID, 0, -56);
        }
        if (s_warn_cruise) {
            lv_obj_align(s_warn_cruise, LV_ALIGN_BOTTOM_MID, -46, -56);
        }
        if (s_warn_start_stop) {
            lv_obj_align(s_warn_start_stop, LV_ALIGN_BOTTOM_MID, 46, -56);
        }
        if (s_turn_left) {
            lv_obj_align(s_turn_left, LV_ALIGN_CENTER, -130, -19);
        }
        if (s_turn_right) {
            lv_obj_align(s_turn_right, LV_ALIGN_CENTER, 130, -19);
        }
        if (s_alert) {
            lv_obj_align(s_alert, LV_ALIGN_CENTER, -134, 21);
        }
        if (s_fuel_alert) {
            lv_obj_align(s_fuel_alert, LV_ALIGN_CENTER, 134, 21);
        }
        break;

    case KOLEOS_SKIN_DYNAMIC:
        /* Style 4 DYNAMIC: thick sport RPM sweep, top throttle bar,
         * gear badge cleanly above 3-column COOLANT | TORQUE | FUEL strip. */
        lv_arc_set_bg_angles(s_rpm_arc, 125, 55);
        lv_obj_set_style_arc_width(s_rpm_arc, 30, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_rpm_arc, 30, LV_PART_INDICATOR);
        /* Sport/Dynamic omits the bottom fuel arc so lower warning/status icons stay clear. */
        set_obj_hidden(s_fuel_arc, true);
        set_obj_hidden(s_inner_ring, true);
        lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -154);
        lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -64);
        if (s_speed_unit) {
            lv_obj_align(s_speed_unit, LV_ALIGN_CENTER, 0, -1);
        }
        lv_obj_set_size(s_gear_box, 88, 48);
        lv_obj_set_style_radius(s_gear_box, 8, 0);
        lv_obj_set_style_border_width(s_gear_box, 3, 0);
        lv_obj_align(s_gear_box, LV_ALIGN_CENTER, 0, 39);
        if (s_p1_bar) {
            set_obj_hidden(s_p1_bar, false);
            lv_bar_set_mode(s_p1_bar, LV_BAR_MODE_NORMAL);
            lv_bar_set_range(s_p1_bar, 0, 100);
            lv_obj_set_size(s_p1_bar, 150, 8);
            lv_obj_align(s_p1_bar, LV_ALIGN_CENTER, 0, -133);
        }
        set_obj_hidden(s_p1_bar_zero, true);
        set_obj_hidden(s_p1_bar_cap, true);
        if (s_p1_extra_val && s_p1_extra_cap) {
            set_obj_hidden(s_p1_extra_val, false);
            set_obj_hidden(s_p1_extra_cap, false);
            lv_obj_set_style_text_font(s_p1_extra_val, &lv_font_montserrat_22, 0);
            lv_label_set_text(s_p1_extra_cap, "TORQUE");
            lv_obj_align(s_p1_extra_val, LV_ALIGN_BOTTOM_MID, 0, -134);
            lv_obj_align(s_p1_extra_cap, LV_ALIGN_BOTTOM_MID, 0, -116);
        }
        lv_obj_align(s_cool_val, LV_ALIGN_BOTTOM_LEFT, 82, -134);
        lv_obj_align(s_cool_cap, LV_ALIGN_BOTTOM_LEFT, 82, -116);
        lv_obj_align(s_fuel_val, LV_ALIGN_BOTTOM_RIGHT, -82, -134);
        lv_obj_align(s_fuel_cap, LV_ALIGN_BOTTOM_RIGHT, -82, -116);
        lv_obj_align(s_footer, LV_ALIGN_BOTTOM_MID, 0, -84);
        if (s_warn_brake) {
            lv_obj_align(s_warn_brake, LV_ALIGN_CENTER, -128, -87);
        }
        if (s_warn_seatbelt) {
            lv_obj_align(s_warn_seatbelt, LV_ALIGN_CENTER, 128, -87);
        }
        if (s_warn_epb) {
            lv_obj_align(s_warn_epb, LV_ALIGN_BOTTOM_MID, 0, -49);
        }
        if (s_warn_cruise) {
            lv_obj_align(s_warn_cruise, LV_ALIGN_BOTTOM_MID, -46, -49);
        }
        if (s_warn_start_stop) {
            lv_obj_align(s_warn_start_stop, LV_ALIGN_BOTTOM_MID, 46, -49);
        }
        if (s_turn_left) {
            lv_obj_align(s_turn_left, LV_ALIGN_CENTER, -128, -43);
        }
        if (s_turn_right) {
            lv_obj_align(s_turn_right, LV_ALIGN_CENTER, 128, -43);
        }
        if (s_alert) {
            lv_obj_align(s_alert, LV_ALIGN_CENTER, -132, 16);
        }
        if (s_fuel_alert) {
            lv_obj_align(s_fuel_alert, LV_ALIGN_CENTER, 132, 16);
        }
        break;

    case KOLEOS_SKIN_COMFORT:
    default:
        /* Style 2 COMFORT: classic balanced Koleos II layout. */
        lv_arc_set_bg_angles(s_rpm_arc, 135, 45);
        lv_obj_set_style_arc_width(s_rpm_arc, 22, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_rpm_arc, 22, LV_PART_INDICATOR);
        set_obj_hidden(s_fuel_arc, false);
        lv_arc_set_bg_angles(s_fuel_arc, 55, 125);
        lv_obj_set_style_arc_width(s_fuel_arc, 12, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_fuel_arc, 12, LV_PART_INDICATOR);
        set_obj_hidden(s_inner_ring, true);
        lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -140);
        lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -50);
        if (s_speed_unit) {
            lv_obj_align(s_speed_unit, LV_ALIGN_CENTER, 0, 20);
        }
        lv_obj_set_size(s_gear_box, 88, 58);
        lv_obj_set_style_radius(s_gear_box, 12, 0);
        lv_obj_set_style_border_width(s_gear_box, 2, 0);
        lv_obj_align(s_gear_box, LV_ALIGN_CENTER, 0, 70);
        set_obj_hidden(s_p1_bar, true);
        set_obj_hidden(s_p1_bar_zero, true);
        set_obj_hidden(s_p1_bar_cap, true);
        set_obj_hidden(s_p1_extra_val, true);
        set_obj_hidden(s_p1_extra_cap, true);
        lv_obj_align(s_cool_val, LV_ALIGN_BOTTOM_LEFT, 78, -168);
        lv_obj_align(s_cool_cap, LV_ALIGN_BOTTOM_LEFT, 72, -141);
        lv_obj_align(s_fuel_val, LV_ALIGN_BOTTOM_RIGHT, -78, -168);
        lv_obj_align(s_fuel_cap, LV_ALIGN_BOTTOM_RIGHT, -72, -141);
        lv_obj_align(s_footer, LV_ALIGN_BOTTOM_MID, 0, -96);
        if (s_warn_brake) {
            lv_obj_align(s_warn_brake, LV_ALIGN_CENTER, -138, -73);
        }
        if (s_warn_seatbelt) {
            lv_obj_align(s_warn_seatbelt, LV_ALIGN_CENTER, 138, -73);
        }
        if (s_warn_epb) {
            lv_obj_align(s_warn_epb, LV_ALIGN_BOTTOM_MID, 0, -58);
        }
        if (s_warn_cruise) {
            lv_obj_align(s_warn_cruise, LV_ALIGN_BOTTOM_MID, -46, -58);
        }
        if (s_warn_start_stop) {
            lv_obj_align(s_warn_start_stop, LV_ALIGN_BOTTOM_MID, 46, -58);
        }
        if (s_turn_left) {
            lv_obj_align(s_turn_left, LV_ALIGN_CENTER, -138, -29);
        }
        if (s_turn_right) {
            lv_obj_align(s_turn_right, LV_ALIGN_CENTER, 138, -29);
        }
        if (s_alert) {
            lv_obj_align(s_alert, LV_ALIGN_CENTER, -138, 13);
        }
        if (s_fuel_alert) {
            lv_obj_align(s_fuel_alert, LV_ALIGN_CENTER, 138, 13);
        }
        break;
    }
}

static void apply_theme(const vehicle_telemetry_t *t)
{
    uint32_t skin = (uint32_t)koleos_resolve_p1_skin(t);
    uint32_t color = (uint32_t)koleos_resolve_p1_color(t);
    uint32_t key = (skin << 8) | color;
    if (key == s_last_theme_key) {
        return;
    }
    s_last_theme_key = key;
    s_theme = resolve_theme(t);

    /* Only rearrange P1 layout geometry when the Style actually changed. */
    if (skin != s_last_skin) {
        s_last_skin = skin;
        apply_p1_layout(skin);
    }

    if (s_rpm_arc) {
        lv_obj_set_style_arc_color(s_rpm_arc, s_theme.track, LV_PART_MAIN);
    }
    if (s_fuel_arc) {
        lv_obj_set_style_arc_color(s_fuel_arc, s_theme.fuel_bg, LV_PART_MAIN);
    }
    if (s_inner_ring) {
        lv_obj_set_style_arc_color(s_inner_ring, s_theme.accent, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(s_inner_ring, LV_OPA_40, LV_PART_MAIN);
    }
    if (s_p1_bar) {
        lv_obj_set_style_bg_color(s_p1_bar, s_theme.track, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_p1_bar, s_theme.accent, LV_PART_INDICATOR);
    }
    if (s_p1_extra_val) {
        set_text_color(s_p1_extra_val, s_theme.accent);
    }
    if (s_gear_box) {
        set_bg_color(s_gear_box, s_theme.card_bg);
        set_border_color(s_gear_box, s_theme.accent);
    }
    if (s_steer_arc) {
        lv_obj_set_style_arc_color(s_steer_arc, s_theme.track, LV_PART_MAIN);
        set_arc_color(s_steer_arc, s_theme.accent);
    }
    if (s_steer_val) {
        set_text_color(s_steer_val, s_theme.accent);
    }
    if (s_att_meter && s_att_scale) {
        lv_meter_set_scale_major_ticks(s_att_meter, s_att_scale, 20, 2, 9, s_theme.accent, 10);
        lv_obj_invalidate(s_att_meter);
    }
    if (s_cross_v) {
        lv_obj_set_style_line_color(s_cross_v, s_theme.accent, 0);
    }
    if (s_roll_lbl) {
        set_text_color(s_roll_lbl, s_theme.accent);
    }
    if (s_batt_card) {
        set_bg_color(s_batt_card, s_theme.card_bg);
    }
    if (s_cvt_card) {
        set_bg_color(s_cvt_card, s_theme.card_bg);
        set_border_color(s_cvt_card, s_theme.accent);
    }
    if (s_cvt_spd_line) {
        set_text_color(s_cvt_spd_line, s_theme.accent);
    }
    if (s_att_zero && !s_att_zero_flashing) {
        set_bg_color(s_att_zero, s_theme.card_bg);
        set_border_color(s_att_zero, s_theme.accent);
    }
    if (s_gm_lat) {
        set_text_color(s_gm_lat, s_theme.accent);
    }
    if (s_gm_lon) {
        set_text_color(s_gm_lon, s_theme.accent);
    }
    if (s_gm_zero) {
        set_bg_color(s_gm_zero, s_theme.card_bg);
        set_border_color(s_gm_zero, s_theme.accent);
    }
    if (s_ota_badge) {
        set_bg_color(s_ota_badge, s_theme.card_bg);
    }
    if (s_ota_bar) {
        lv_obj_set_style_bg_color(s_ota_bar, s_theme.track, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_ota_bar, s_theme.accent, LV_PART_INDICATOR);
    }
    if (s_ota_src) {
        set_bg_color(s_ota_src, s_theme.card_bg);
        set_border_color(s_ota_src, s_theme.accent);
        set_text_color(btn_label(s_ota_src), s_theme.accent);
    }
    if (s_ota_ap) {
        set_bg_color(s_ota_ap, s_theme.card_bg);
        set_border_color(s_ota_ap, s_theme.accent);
        set_text_color(btn_label(s_ota_ap), s_theme.accent);
    }
    if (s_ota_url) {
        set_bg_color(s_ota_url, s_theme.card_bg);
    }
    if (s_ota_stop) {
        set_bg_color(s_ota_stop, s_theme.card_bg);
    }
    if (s_can_log_btn) {
        set_bg_color(s_can_log_btn, s_theme.card_bg);
    }
    if (s_ble_pair_btn) {
        set_bg_color(s_ble_pair_btn, s_theme.card_bg);
    }
    if (s_ble_clear_btn) {
        set_bg_color(s_ble_clear_btn, s_theme.card_bg);
    }
    if (s_sum_cool) {
        set_text_color(s_sum_cool, s_theme.accent);
    }
    if (s_sum_cvt) {
        set_text_color(s_sum_cvt, s_theme.accent);
    }
    if (s_sum_volt) {
        set_text_color(s_sum_volt, s_theme.accent);
    }
    if (s_fun_orb) {
        set_bg_color(s_fun_orb, s_theme.card_bg);
        set_border_color(s_fun_orb, s_theme.accent);
    }
    if (s_fun_head) {
        lv_obj_invalidate(s_fun_head);
    }
    if (s_fun_wave_line) {
        lv_obj_set_style_line_color(s_fun_wave_line, s_theme.accent, 0);
    }
    if (s_fun_badge) {
        set_bg_color(s_fun_badge, s_theme.card_bg);
        set_border_color(s_fun_badge, s_theme.accent);
    }
    if (s_boot_ring) {
        set_arc_color(s_boot_ring, s_theme.accent);
    }
    if (s_p8_rpm_arc) {
        lv_obj_set_style_arc_color(s_p8_rpm_arc, s_theme.track, LV_PART_MAIN);
    }
    if (s_p8_gear_box) {
        set_bg_color(s_p8_gear_box, s_theme.card_bg);
    }
    if (s_p8_trq_val) {
        set_text_color(s_p8_trq_val, s_theme.accent);
    }
    if (s_boot_logo) {
        lv_obj_invalidate(s_boot_logo);
    }
    if (s_boot_sub) {
        set_text_color(s_boot_sub, s_theme.accent);
    }
    if (s_fade_sub) {
        set_text_color(s_fade_sub, s_theme.accent);
    }
    update_page_dots();
}

static void dial_push_if_visible(lv_obj_t *obj, lv_obj_t **out, int *cnt, int max_out)
{
    if (obj != NULL && *cnt < max_out && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) {
        out[(*cnt)++] = obj;
    }
}

static int dial_collect_focus_items(int page, lv_obj_t **out, int max_out)
{
    int cnt = 0;
    if (out == NULL || max_out <= 0) {
        return 0;
    }
    switch (page) {
    case 0: /* P1 main gauge */
        dial_push_if_visible(s_alert, out, &cnt, max_out);
        break;
    case 2: /* P3 attitude */
        dial_push_if_visible(s_att_zero, out, &cnt, max_out);
        break;
    case 3: /* P4 G-meter */
        dial_push_if_visible(s_gm_zero, out, &cnt, max_out);
        break;
    case 4: /* P5 Ponyo / Hydro Ball */
        dial_push_if_visible(s_fun_title, out, &cnt, max_out);
        dial_push_if_visible(s_fun_orb, out, &cnt, max_out);
        dial_push_if_visible(s_fun_badge, out, &cnt, max_out);
        break;
    case 5: /* P6 daily trip stats */
        dial_push_if_visible(s_st_mode_btn, out, &cnt, max_out);
        dial_push_if_visible(s_st_reset_btn, out, &cnt, max_out);
        for (int i = 0; i < KOLEOS_STATS_DAYS; ++i) {
            dial_push_if_visible(s_st_bar_btn[i], out, &cnt, max_out);
        }
        break;
    case 6: /* P7 OTA / CAN log / BLE remote */
        dial_push_if_visible(s_ota_src, out, &cnt, max_out);
        dial_push_if_visible(s_ota_ap, out, &cnt, max_out);
        dial_push_if_visible(s_ota_url, out, &cnt, max_out);
        dial_push_if_visible(s_ota_stop, out, &cnt, max_out);
        dial_push_if_visible(s_can_log_btn, out, &cnt, max_out);
        dial_push_if_visible(s_ble_pair_btn, out, &cnt, max_out);
        dial_push_if_visible(s_ble_clear_btn, out, &cnt, max_out);
        break;
    default:
        break;
    }
    return cnt;
}

static void dial_set_highlight(lv_obj_t *obj)
{
    if (s_dial_focused_obj != NULL && s_dial_focused_obj != obj) {
        lv_obj_set_style_outline_width(s_dial_focused_obj, 0, 0);
        lv_obj_set_style_outline_opa(s_dial_focused_obj, LV_OPA_TRANSP, 0);
        lv_obj_invalidate(s_dial_focused_obj);
    }
    s_dial_focused_obj = obj;
    if (obj != NULL) {
        lv_obj_set_style_outline_color(obj, s_theme.accent, 0);
        lv_obj_set_style_outline_width(obj, 3, 0);
        lv_obj_set_style_outline_pad(obj, 3, 0);
        lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, 0);
        lv_obj_invalidate(obj);
    }
}

static void dial_show_pill(const char *txt, uint32_t now_ms, uint32_t ttl_ms)
{
    if (s_dial_pill == NULL || s_dial_pill_lbl == NULL || txt == NULL) {
        return;
    }
    lv_label_set_text(s_dial_pill_lbl, txt);
    lv_obj_set_style_border_color(s_dial_pill, s_theme.accent, 0);
    set_obj_hidden(s_dial_pill, false);
    s_dial_pill_hide_ms = now_ms + ttl_ms;
}

static void dial_exit_mode(void)
{
    dial_set_highlight(NULL);
    s_dial_mode = DIAL_MODE_PAGE;
    s_dial_focus_idx = 0;
    s_dial_expire_ms = 0u;
    s_dial_pill_hide_ms = 0u;
    if (s_dial_pill != NULL) {
        set_obj_hidden(s_dial_pill, true);
    }
}

static void show_page(int page)
{
    int prev = s_page;
    if (page < 0) {
        page = KOLEOS_PAGE_COUNT - 1;
    }
    if (page >= KOLEOS_PAGE_COUNT) {
        page = 0;
    }
    s_page = page;
    if (s_tv) {
        lv_obj_set_tile_id(s_tv, (uint32_t)page, 0, LV_ANIM_OFF);
    }
    if (page != prev && s_dial_mode != DIAL_MODE_PAGE) {
        dial_exit_mode();
    }
    if (s_root && page != prev) {
        lv_obj_invalidate(s_root);
    }
    update_page_dots();
}

#ifdef KOLEOS_UI_HOST_PREVIEW
void koleos_ui_host_show_page(int page)
{
    show_page(page);
}
#endif

static void on_tile_changed(lv_event_t *e)
{
    int prev = s_page;
    (void)e;
    lv_obj_t *tile = lv_tileview_get_tile_act(s_tv);
    for (int i = 0; i < KOLEOS_PAGE_COUNT; ++i) {
        if (tile == s_pages[i]) {
            s_page = i;
            break;
        }
    }
    if (s_page != prev && s_dial_mode != DIAL_MODE_PAGE) {
        dial_exit_mode();
    }
    if (s_root && s_page != prev) {
        lv_obj_invalidate(s_root);
    }
    update_page_dots();
}

static void on_root_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        lv_indev_t *indev = lv_indev_get_act();
        if (indev != NULL) {
            lv_indev_get_point(indev, &s_edge_drag_pt);
            s_edge_drag_page = s_page;
            s_edge_drag_active = true;
        }
        return;
    }
    if (code == LV_EVENT_RELEASED) {
        if (s_edge_drag_active) {
            s_edge_drag_active = false;
            lv_indev_t *indev = lv_indev_get_act();
            if (indev != NULL && s_page == s_edge_drag_page) {
                lv_point_t end_pt;
                lv_indev_get_point(indev, &end_pt);
                lv_coord_t dx = (lv_coord_t)(end_pt.x - s_edge_drag_pt.x);
                lv_coord_t dy = (lv_coord_t)(end_pt.y - s_edge_drag_pt.y);
                lv_coord_t adx = (dx < 0) ? (lv_coord_t)(-dx) : dx;
                lv_coord_t ady = (dy < 0) ? (lv_coord_t)(-dy) : dy;
                if (adx > 42 && adx > ady) {
                    if (s_page == 0 && dx > 0) {
                        show_page(KOLEOS_PAGE_COUNT - 1);
                        return;
                    }
                    if (s_page == (KOLEOS_PAGE_COUNT - 1) && dx < 0) {
                        show_page(0);
                        return;
                    }
                }
            }
        }
        return;
    }
    if (code != LV_EVENT_CLICKED) {
        return;
    }
    uint32_t now = lv_tick_get();
    if (s_last_tap_ms != 0 && (now - s_last_tap_ms) < 350) {
        show_page(0);
        s_last_tap_ms = 0;
    } else {
        s_last_tap_ms = now;
    }
}

static void on_alert(lv_event_t *e)
{
    (void)e;
    show_page(2);
}

static void on_att_tick(lv_event_t *e)
{
    lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
    if (!dsc || dsc->part != LV_PART_TICKS || !dsc->text) {
        return;
    }
    dsc->text = "";
}

static lv_obj_t *make_att_mark(lv_obj_t *page, const char *text, lv_coord_t dx, lv_coord_t dy)
{
    lv_obj_t *lbl = make_label(page, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(lbl, text);
    lv_obj_align_to(lbl, s_att_meter, LV_ALIGN_CENTER, dx, dy);
    return lbl;
}

static void on_draw_warn_brake(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);

    /* Pivot arm + depressed pedal pad + side shoe arcs in crisp red */
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = COL_RED;
    arc.width = 3;
    arc.rounded = 1;
    arc.opa = LV_OPA_COVER;
    lv_point_t ac = {cx, cy};
    lv_draw_arc(draw_ctx, &arc, &ac, 16, 135, 225);
    lv_draw_arc(draw_ctx, &arc, &ac, 16, 315, 45);

    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = COL_RED;
    ln.width = 3;
    ln.round_start = 1;
    ln.round_end = 1;
    ln.opa = LV_OPA_COVER;
    /* Pedal lever */
    lv_point_t arm0 = {(lv_coord_t)(cx + 5), (lv_coord_t)(cy - 10)};
    lv_point_t arm1 = {(lv_coord_t)(cx - 3), (lv_coord_t)(cy + 3)};
    lv_draw_line(draw_ctx, &ln, &arm0, &arm1);
    /* Wide pedal foot pad */
    lv_draw_line_dsc_t pad = ln;
    pad.width = 5;
    lv_point_t p0 = {(lv_coord_t)(cx - 8), (lv_coord_t)(cy + 6)};
    lv_point_t p1 = {(lv_coord_t)(cx + 4), (lv_coord_t)(cy + 1)};
    lv_draw_line(draw_ctx, &pad, &p0, &p1);
    /* Pressure accent ticks */
    lv_draw_line_dsc_t tk = ln;
    tk.width = 2;
    lv_point_t t0 = {(lv_coord_t)(cx - 6), (lv_coord_t)(cy - 8)};
    lv_point_t t1 = {(lv_coord_t)(cx - 3), (lv_coord_t)(cy - 4)};
    lv_draw_line(draw_ctx, &tk, &t0, &t1);
    lv_point_t t2 = {(lv_coord_t)(cx - 10), (lv_coord_t)(cy - 3)};
    lv_point_t t3 = {(lv_coord_t)(cx - 6), (lv_coord_t)(cy - 1)};
    lv_draw_line(draw_ctx, &tk, &t2, &t3);
}

static void on_draw_warn_seatbelt(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);

    /* Head circle */
    lv_draw_rect_dsc_t hd;
    lv_draw_rect_dsc_init(&hd);
    hd.bg_color = COL_RED;
    hd.bg_opa = LV_OPA_COVER;
    hd.border_width = 0;
    hd.radius = LV_RADIUS_CIRCLE;
    lv_area_t ha = {
        (lv_coord_t)(cx - 5), (lv_coord_t)(cy - 14),
        (lv_coord_t)(cx + 5), (lv_coord_t)(cy - 4)
    };
    lv_draw_rect(draw_ctx, &hd, &ha);

    /* Seated torso outline */
    lv_draw_rect_dsc_t bd;
    lv_draw_rect_dsc_init(&bd);
    bd.bg_opa = LV_OPA_TRANSP;
    bd.border_color = COL_RED;
    bd.border_width = 3;
    bd.border_opa = LV_OPA_COVER;
    bd.radius = 6;
    lv_area_t ba = {
        (lv_coord_t)(cx - 10), (lv_coord_t)(cy - 1),
        (lv_coord_t)(cx + 10), (lv_coord_t)(cy + 14)
    };
    lv_draw_rect(draw_ctx, &bd, &ba);

    /* Diagonal seatbelt sash across torso */
    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = COL_RED;
    ln.width = 4;
    ln.round_start = 1;
    ln.round_end = 1;
    ln.opa = LV_OPA_COVER;
    lv_point_t s0 = {(lv_coord_t)(cx + 11), (lv_coord_t)(cy - 3)};
    lv_point_t s1 = {(lv_coord_t)(cx - 11), (lv_coord_t)(cy + 11)};
    lv_draw_line(draw_ctx, &ln, &s0, &s1);
}

static void on_draw_warn_epb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = COL_RED;
    arc.width = 2;
    arc.rounded = 1;
    arc.opa = LV_OPA_COVER;
    lv_point_t ac = {cx, cy};
    /* Inner circle */
    lv_draw_arc(draw_ctx, &arc, &ac, 10, 0, 360);
    /* Outer brake-shoe arcs */
    lv_draw_arc(draw_ctx, &arc, &ac, 15, 130, 230);
    lv_draw_arc(draw_ctx, &arc, &ac, 15, 310, 50);
}

static void on_draw_warn_cruise(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);

    if (s_cruise_ui_mode == KOLEOS_CRUISE_LIMITER) {
        /* Speed Limiter (0x412 B3 = 0x28): amber upper gauge arch + limit tick above "LIM" label */
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = COL_AMBER;
        arc.width = 2;
        arc.rounded = 1;
        arc.opa = LV_OPA_COVER;
        lv_point_t ac = {cx, (lv_coord_t)(cy - 2)};
        lv_draw_arc(draw_ctx, &arc, &ac, 12, 190, 350);

        lv_draw_line_dsc_t ln;
        lv_draw_line_dsc_init(&ln);
        ln.color = COL_AMBER;
        ln.width = 2;
        ln.round_start = 1;
        ln.round_end = 1;
        ln.opa = LV_OPA_COVER;
        lv_point_t bar0 = {(lv_coord_t)(cx - 11), (lv_coord_t)(cy - 2)};
        lv_point_t bar1 = {(lv_coord_t)(cx + 11), (lv_coord_t)(cy - 2)};
        lv_draw_line(draw_ctx, &ln, &bar0, &bar1);

        lv_point_t nd0 = {(lv_coord_t)(cx - 2), (lv_coord_t)(cy - 2)};
        lv_point_t nd1 = {(lv_coord_t)(cx + 5), (lv_coord_t)(cy - 9)};
        lv_draw_line(draw_ctx, &ln, &nd0, &nd1);
    } else if (s_cruise_ui_mode == KOLEOS_CRUISE_ON) {
        /* Cruise Control (0x412 B3 = 0x58): green speedometer dial + needle + outer setpoint arrow */
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = COL_OK;
        arc.width = 2;
        arc.rounded = 1;
        arc.opa = LV_OPA_COVER;
        lv_point_t ac = {cx, (lv_coord_t)(cy + 1)};
        lv_draw_arc(draw_ctx, &arc, &ac, 12, 145, 35);

        lv_draw_line_dsc_t ln;
        lv_draw_line_dsc_init(&ln);
        ln.color = COL_OK;
        ln.width = 2;
        ln.round_start = 1;
        ln.round_end = 1;
        ln.opa = LV_OPA_COVER;
        lv_point_t nd0 = {cx, (lv_coord_t)(cy + 1)};
        lv_point_t nd1 = {(lv_coord_t)(cx + 7), (lv_coord_t)(cy - 6)};
        lv_draw_line(draw_ctx, &ln, &nd0, &nd1);

        lv_draw_rect_dsc_t hub;
        lv_draw_rect_dsc_init(&hub);
        hub.bg_color = COL_OK;
        hub.bg_opa = LV_OPA_COVER;
        hub.border_width = 0;
        hub.radius = LV_RADIUS_CIRCLE;
        lv_area_t ha = {
            (lv_coord_t)(cx - 2), (lv_coord_t)(cy - 1),
            (lv_coord_t)(cx + 2), (lv_coord_t)(cy + 3)
        };
        lv_draw_rect(draw_ctx, &hub, &ha);

        lv_draw_rect_dsc_t tri_dsc;
        lv_draw_rect_dsc_init(&tri_dsc);
        tri_dsc.bg_color = COL_OK;
        tri_dsc.bg_opa = LV_OPA_COVER;
        tri_dsc.border_width = 0;
        lv_point_t tri[3] = {
            {(lv_coord_t)(cx + 7), (lv_coord_t)(cy - 6)},
            {(lv_coord_t)(cx + 14), (lv_coord_t)(cy - 10)},
            {(lv_coord_t)(cx + 11), (lv_coord_t)(cy - 3)},
        };
        lv_draw_polygon(draw_ctx, &tri_dsc, tri, 3);
    }
}

static void on_draw_warn_start_stop(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);
    lv_color_t col = s_start_stop_ui_off ? COL_AMBER : COL_OK;

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = col;
    arc.width = 2;
    arc.rounded = 1;
    arc.opa = LV_OPA_COVER;
    lv_point_t ac = {cx, cy};
    lv_draw_arc(draw_ctx, &arc, &ac, 12, 30, 305);

    /* Clockwise arrowhead at upper-right end of circular loop */
    lv_draw_rect_dsc_t arrow;
    lv_draw_rect_dsc_init(&arrow);
    arrow.bg_color = col;
    arrow.bg_opa = LV_OPA_COVER;
    arrow.border_width = 0;
    lv_point_t tri[3] = {
        {(lv_coord_t)(cx + 11), (lv_coord_t)(cy - 7)},
        {(lv_coord_t)(cx + 8), (lv_coord_t)(cy - 13)},
        {(lv_coord_t)(cx + 4), (lv_coord_t)(cy - 7)},
    };
    lv_draw_polygon(draw_ctx, &arrow, tri, 3);

    /* Diagonal slash when Auto Start-Stop is disabled (0x411 B4 = 0x80) */
    if (s_start_stop_ui_off) {
        lv_draw_line_dsc_t ln;
        lv_draw_line_dsc_init(&ln);
        ln.color = COL_AMBER;
        ln.width = 2;
        ln.round_start = 1;
        ln.round_end = 1;
        ln.opa = LV_OPA_COVER;
        lv_point_t s0 = {(lv_coord_t)(cx + 11), (lv_coord_t)(cy - 11)};
        lv_point_t s1 = {(lv_coord_t)(cx - 11), (lv_coord_t)(cy + 11)};
        lv_draw_line(draw_ctx, &ln, &s0, &s1);
    }
}

static void draw_turn_arrow(lv_event_t *e, int dir)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = COL_OK;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;

    lv_point_t tri[3];
    lv_area_t shaft;
    if (dir < 0) {
        tri[0].x = (lv_coord_t)(cx - 14);
        tri[0].y = cy;
        tri[1].x = (lv_coord_t)(cx - 2);
        tri[1].y = (lv_coord_t)(cy - 10);
        tri[2].x = (lv_coord_t)(cx - 2);
        tri[2].y = (lv_coord_t)(cy + 10);
        shaft.x1 = (lv_coord_t)(cx - 2);
        shaft.y1 = (lv_coord_t)(cy - 4);
        shaft.x2 = (lv_coord_t)(cx + 13);
        shaft.y2 = (lv_coord_t)(cy + 4);
    } else {
        tri[0].x = (lv_coord_t)(cx + 14);
        tri[0].y = cy;
        tri[1].x = (lv_coord_t)(cx + 2);
        tri[1].y = (lv_coord_t)(cy - 10);
        tri[2].x = (lv_coord_t)(cx + 2);
        tri[2].y = (lv_coord_t)(cy + 10);
        shaft.x1 = (lv_coord_t)(cx - 13);
        shaft.y1 = (lv_coord_t)(cy - 4);
        shaft.x2 = (lv_coord_t)(cx + 2);
        shaft.y2 = (lv_coord_t)(cy + 4);
    }
    dsc.radius = 2;
    lv_draw_rect(draw_ctx, &dsc, &shaft);
    dsc.radius = 0;
    lv_draw_polygon(draw_ctx, &dsc, tri, 3);
}

static void on_draw_turn_left(lv_event_t *e)
{
    draw_turn_arrow(e, -1);
}

static void on_draw_turn_right(lv_event_t *e)
{
    draw_turn_arrow(e, 1);
}

static lv_obj_t *make_warn_icon(lv_obj_t *parent, lv_coord_t size, lv_event_cb_t draw_cb)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_set_size(obj, size, size);
    style_plain(obj);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(obj, draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    return obj;
}

static void build_p1(lv_obj_t *page)
{
    s_rpm_arc = make_arc(page, 438, 135, 45, COL_RPM_BG, COL_OK, 22);
    lv_arc_set_range(s_rpm_arc, 0, 6500);

    s_fuel_arc = make_arc(page, 384, 55, 125, COL_FUEL_BG, COL_INFO, 12);
    lv_arc_set_mode(s_fuel_arc, LV_ARC_MODE_REVERSE);
    lv_arc_set_value(s_fuel_arc, 0);

    s_inner_ring = make_arc(page, 376, 0, 360, COL_INFO, COL_INFO, 3);
    lv_arc_set_value(s_inner_ring, 0);
    lv_obj_add_flag(s_inner_ring, LV_OBJ_FLAG_HIDDEN);

    s_status = make_label(page, &lv_font_montserrat_24, COL_OK);
    lv_label_set_text(s_status, "COMFORT");
    lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -140);

    s_speed = make_label(page, &koleos_font_speed_128, COL_WHITE);
    lv_label_set_text(s_speed, "0");
    lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -50);

    s_speed_unit = make_label(page, &lv_font_montserrat_20, COL_SEC);
    lv_label_set_text(s_speed_unit, "km/h");
    lv_obj_align(s_speed_unit, LV_ALIGN_CENTER, 0, 20);

    s_p1_extra_val = make_label(page, &lv_font_montserrat_22, COL_INFO);
    lv_label_set_text(s_p1_extra_val, "--");
    lv_obj_add_flag(s_p1_extra_val, LV_OBJ_FLAG_HIDDEN);
    s_p1_extra_cap = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_p1_extra_cap, "");
    lv_obj_add_flag(s_p1_extra_cap, LV_OBJ_FLAG_HIDDEN);

    s_p1_bar = lv_bar_create(page);
    lv_bar_set_range(s_p1_bar, 0, 100);
    lv_bar_set_value(s_p1_bar, 0, LV_ANIM_OFF);
    lv_obj_set_size(s_p1_bar, 160, 8);
    lv_obj_set_style_bg_color(s_p1_bar, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_p1_bar, COL_INFO, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_p1_bar, 5, LV_PART_MAIN);
    lv_obj_set_style_radius(s_p1_bar, 5, LV_PART_INDICATOR);
    lv_obj_add_flag(s_p1_bar, LV_OBJ_FLAG_HIDDEN);

    s_p1_bar_zero = lv_obj_create(page);
    lv_obj_remove_style_all(s_p1_bar_zero);
    lv_obj_set_size(s_p1_bar_zero, 2, 8);
    lv_obj_set_style_bg_color(s_p1_bar_zero, COL_WHITE, 0);
    lv_obj_set_style_bg_opa(s_p1_bar_zero, LV_OPA_60, 0);
    lv_obj_clear_flag(s_p1_bar_zero, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_p1_bar_zero, LV_OBJ_FLAG_HIDDEN);

    s_p1_bar_cap = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(s_p1_bar_cap, "TRQ --Nm");
    lv_obj_add_flag(s_p1_bar_cap, LV_OBJ_FLAG_HIDDEN);

    s_gear_box = lv_obj_create(page);
    lv_obj_set_size(s_gear_box, 88, 58);
    lv_obj_align(s_gear_box, LV_ALIGN_CENTER, 0, 70);
    lv_obj_set_style_bg_color(s_gear_box, COL_CARD, 0);
    lv_obj_set_style_border_color(s_gear_box, COL_INFO, 0);
    lv_obj_set_style_border_width(s_gear_box, 2, 0);
    lv_obj_set_style_radius(s_gear_box, 12, 0);
    lv_obj_set_style_pad_all(s_gear_box, 0, 0);
    lv_obj_clear_flag(s_gear_box, LV_OBJ_FLAG_SCROLLABLE);
    s_gear = make_label(s_gear_box, &lv_font_montserrat_32, COL_WHITE);
    lv_label_set_text(s_gear, "-");
    lv_obj_center(s_gear);

    s_cool_val = make_label(page, &lv_font_montserrat_28, COL_INFO);
    lv_label_set_text(s_cool_val, "--°C");
    lv_obj_set_style_text_align(s_cool_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_cool_val, LV_ALIGN_BOTTOM_LEFT, 78, -168);
    s_cool_cap = make_label(page, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_cool_cap, "COOLANT");
    lv_obj_align(s_cool_cap, LV_ALIGN_BOTTOM_LEFT, 72, -141);

    s_fuel_val = make_label(page, &lv_font_montserrat_28, COL_INFO);
    lv_label_set_text(s_fuel_val, "-- L");
    lv_obj_set_style_text_align(s_fuel_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_fuel_val, LV_ALIGN_BOTTOM_RIGHT, -78, -168);
    s_fuel_cap = make_label(page, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_fuel_cap, "FUEL");
    lv_obj_align(s_fuel_cap, LV_ALIGN_BOTTOM_RIGHT, -72, -141);

    s_footer = make_label(page, &lv_font_montserrat_16, COL_SEC);
    lv_label_set_text(s_footer, "--.-V | -- km | --%");
    lv_obj_set_style_text_align(s_footer, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_footer, LV_ALIGN_BOTTOM_MID, 0, -96);

    s_warn_brake = make_warn_icon(page, 38, on_draw_warn_brake);
    lv_obj_align(s_warn_brake, LV_ALIGN_CENTER, -138, -73);

    s_warn_seatbelt = make_warn_icon(page, 38, on_draw_warn_seatbelt);
    lv_obj_align(s_warn_seatbelt, LV_ALIGN_CENTER, 138, -73);

    s_warn_epb = make_warn_icon(page, 34, on_draw_warn_epb);
    lv_obj_align(s_warn_epb, LV_ALIGN_BOTTOM_MID, 0, -58);
    {
        lv_obj_t *epb_p = make_label(s_warn_epb, &lv_font_montserrat_16, COL_RED);
        lv_label_set_text(epb_p, "P");
        lv_obj_center(epb_p);
    }

    s_warn_cruise = make_warn_icon(page, 34, on_draw_warn_cruise);
    lv_obj_align(s_warn_cruise, LV_ALIGN_BOTTOM_MID, -46, -58);
    s_warn_cruise_lbl = make_label(s_warn_cruise, &lv_font_montserrat_12, COL_AMBER);
    lv_label_set_text(s_warn_cruise_lbl, "LIM");
    lv_obj_align(s_warn_cruise_lbl, LV_ALIGN_CENTER, 0, 7);
    lv_obj_add_flag(s_warn_cruise_lbl, LV_OBJ_FLAG_HIDDEN);

    s_warn_start_stop = make_warn_icon(page, 34, on_draw_warn_start_stop);
    lv_obj_align(s_warn_start_stop, LV_ALIGN_BOTTOM_MID, 46, -58);
    s_warn_start_stop_lbl = make_label(s_warn_start_stop, &lv_font_montserrat_14, COL_OK);
    lv_label_set_text(s_warn_start_stop_lbl, "A");
    lv_obj_center(s_warn_start_stop_lbl);

    s_turn_left = make_warn_icon(page, 34, on_draw_turn_left);
    lv_obj_align(s_turn_left, LV_ALIGN_CENTER, -138, -29);

    s_turn_right = make_warn_icon(page, 34, on_draw_turn_right);
    lv_obj_align(s_turn_right, LV_ALIGN_CENTER, 138, -29);

    s_alert = lv_btn_create(page);
    lv_obj_set_size(s_alert, 58, 24);
    lv_obj_align(s_alert, LV_ALIGN_CENTER, -138, 13);
    lv_obj_set_style_bg_color(s_alert, COL_AMBER, 0);
    lv_obj_set_style_radius(s_alert, 12, 0);
    lv_obj_t *al = lv_label_create(s_alert);
    lv_label_set_text(al, "CVT");
    lv_obj_set_style_text_color(al, COL_BG, 0);
    lv_obj_center(al);
    lv_obj_add_flag(s_alert, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_alert, on_alert, LV_EVENT_CLICKED, NULL);

    s_fuel_alert = lv_btn_create(page);
    lv_obj_set_size(s_fuel_alert, 58, 24);
    lv_obj_align(s_fuel_alert, LV_ALIGN_CENTER, 138, 13);
    lv_obj_set_style_bg_color(s_fuel_alert, COL_AMBER, 0);
    lv_obj_set_style_radius(s_fuel_alert, 12, 0);
    lv_obj_clear_flag(s_fuel_alert, LV_OBJ_FLAG_CLICKABLE);
    s_fuel_alert_lbl = lv_label_create(s_fuel_alert);
    lv_label_set_text(s_fuel_alert_lbl, "FUEL");
    lv_obj_set_style_text_color(s_fuel_alert_lbl, COL_BG, 0);
    lv_obj_center(s_fuel_alert_lbl);
    lv_obj_add_flag(s_fuel_alert, LV_OBJ_FLAG_HIDDEN);
}

static void build_tire_card(lv_obj_t *page, int i, lv_coord_t x, lv_coord_t y)
{
    static const char *names[4] = {"FL", "FR", "RR", "RL"};
    bool left = (i == 0 || i == 3);
    lv_align_t align = left ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT;
    lv_text_align_t text_align = left ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT;

    s_tire_card[i] = lv_obj_create(page);
    lv_obj_set_size(s_tire_card[i], 112, 92);
    lv_obj_set_pos(s_tire_card[i], x, y);
    lv_obj_set_style_bg_opa(s_tire_card[i], LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_tire_card[i], 0, 0);
    lv_obj_set_style_outline_width(s_tire_card[i], 0, 0);
    lv_obj_set_style_shadow_width(s_tire_card[i], 0, 0);
    lv_obj_set_style_pad_all(s_tire_card[i], 0, 0);
    lv_obj_clear_flag(s_tire_card[i], LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_tire_card[i], LV_OBJ_FLAG_CLICKABLE);

    s_tire_name[i] = make_label(s_tire_card[i], &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_tire_name[i], names[i]);
    lv_obj_set_width(s_tire_name[i], 112);
    lv_obj_set_style_text_align(s_tire_name[i], text_align, 0);
    lv_obj_align(s_tire_name[i], align, 0, 0);

    s_tire_press[i] = make_label(s_tire_card[i], &lv_font_montserrat_36, COL_OK);
    lv_label_set_text(s_tire_press[i], "--");
    lv_obj_set_width(s_tire_press[i], 112);
    lv_obj_set_style_text_align(s_tire_press[i], text_align, 0);
    lv_obj_align(s_tire_press[i], align, 0, 20);

    s_tire_temp[i] = make_label(s_tire_card[i], &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_tire_temp[i], "bar  --°C");
    lv_obj_set_width(s_tire_temp[i], 112);
    lv_obj_set_style_text_align(s_tire_temp[i], text_align, 0);
    lv_obj_align(s_tire_temp[i], align, 0, 64);
}

static void build_p2(lv_obj_t *page)
{
    lv_obj_t *title = make_label(page, &lv_font_montserrat_24, COL_WHITE);
    lv_label_set_text(title, "TPMS");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    s_car_img = lv_img_create(page);
    lv_img_set_src(s_car_img, &koleos_suv_img);
    lv_obj_align(s_car_img, LV_ALIGN_CENTER, 0, 6);
    lv_obj_clear_flag(s_car_img, LV_OBJ_FLAG_CLICKABLE);

    /* Borderless readouts stay inside the 466 px circle and clear of the car. */
    build_tire_card(page, 0, 64, 90);
    build_tire_card(page, 1, 290, 90);
    build_tire_card(page, 2, 290, 256);
    build_tire_card(page, 3, 64, 256);

    s_tpms_status = make_label(page, &lv_font_montserrat_24, COL_OK);
    lv_label_set_text(s_tpms_status, "TPMS OK");
    lv_obj_align(s_tpms_status, LV_ALIGN_BOTTOM_MID, 0, -40);
}

static lv_obj_t *make_card(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_color_t accent)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, 168, 78);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_style_bg_color(card, COL_CARD, 0);
    lv_obj_set_style_border_color(card, accent, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static void on_att_zero(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_CLICKED && code != LV_EVENT_LONG_PRESSED) {
        return;
    }
    koleos_imu_request_att_cal();
    s_disp_pitch = 0.0f;
    s_disp_roll = 0.0f;
    s_att_zero_flashing = true;
    s_att_zero_flash_ms = lv_tick_get();
    if (s_att_zero) {
        set_border_color(s_att_zero, COL_OK);
        set_text_color(btn_label(s_att_zero), COL_OK);
        set_label_text(btn_label(s_att_zero), "CAL OK");
    }
}

static void build_p3(lv_obj_t *page)
{
    lv_obj_t *title = make_label(page, &lv_font_montserrat_20, COL_WHITE);
    lv_label_set_text(title, "TELEMETRY & POWER");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 32);

    s_steer_arc = lv_arc_create(page);
    lv_obj_set_size(s_steer_arc, 96, 96);
    lv_obj_align(s_steer_arc, LV_ALIGN_LEFT_MID, 28, -36);
    lv_arc_set_rotation(s_steer_arc, 145);
    lv_arc_set_bg_angles(s_steer_arc, 0, 90);
    lv_arc_set_range(s_steer_arc, 0, 100);
    lv_arc_set_value(s_steer_arc, 50);
    lv_obj_remove_style(s_steer_arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(s_steer_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_steer_arc, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_steer_arc, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_steer_arc, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_steer_arc, COL_INFO, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_steer_arc, LV_OPA_TRANSP, 0);

    lv_obj_t *steer_cap = make_label(page, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(steer_cap, "STEERING");
    lv_obj_align(steer_cap, LV_ALIGN_LEFT_MID, 40, -94);
    s_steer_val = make_label(page, &lv_font_montserrat_18, COL_INFO);
    lv_label_set_text(s_steer_val, "STR --");
    lv_obj_align(s_steer_val, LV_ALIGN_LEFT_MID, 40, 16);

    s_att_meter = lv_meter_create(page);
    lv_obj_set_size(s_att_meter, 214, 214);
    lv_obj_align(s_att_meter, LV_ALIGN_TOP_MID, 18, 58);
    lv_obj_set_style_bg_opa(s_att_meter, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_att_meter, 0, 0);
    lv_obj_add_flag(s_att_meter, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_att_meter, on_att_zero, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_set_style_text_font(s_att_meter, &lv_font_montserrat_14, LV_PART_TICKS);
    lv_obj_set_style_text_color(s_att_meter, COL_SEC, LV_PART_TICKS);
    s_att_scale = lv_meter_add_scale(s_att_meter);
    lv_meter_set_scale_ticks(s_att_meter, s_att_scale, 101, 1, 4, COL_SEC);
    lv_meter_set_scale_major_ticks(s_att_meter, s_att_scale, 20, 2, 9, COL_INFO, 10);
    lv_meter_set_scale_range(s_att_meter, s_att_scale, -20, 30, 300, 120);
    lv_obj_add_event_cb(s_att_meter, on_att_tick, LV_EVENT_DRAW_PART_BEGIN, NULL);
    lv_obj_set_style_text_opa(s_att_meter, LV_OPA_TRANSP, LV_PART_TICKS);
    lv_obj_update_layout(page);
    lv_meter_indicator_t *ring = lv_meter_add_arc(s_att_meter, s_att_scale, 3, lv_color_hex(0x1E3A4A), -1);
    lv_meter_set_indicator_start_value(s_att_meter, ring, -20);
    lv_meter_set_indicator_end_value(s_att_meter, ring, 30);

    make_att_mark(page, "30°", 0, -78);
    make_att_mark(page, "10°", 64, -48);
    make_att_mark(page, "0°", 80, 4);
    make_att_mark(page, "-10°", 58, 54);
    make_att_mark(page, "-20°", 0, 80);

    s_cross_h = lv_line_create(page);
    s_cross_v = lv_line_create(page);
    lv_obj_set_style_line_color(s_cross_h, COL_AMBER, 0);
    lv_obj_set_style_line_color(s_cross_v, COL_INFO, 0);
    lv_obj_set_style_line_width(s_cross_h, 4, 0);
    lv_obj_set_style_line_width(s_cross_v, 3, 0);
    lv_obj_set_style_line_rounded(s_cross_h, true, 0);
    lv_obj_set_style_line_rounded(s_cross_v, true, 0);

    s_pitch_lbl = make_label(page, &lv_font_montserrat_18, COL_WHITE);
    lv_obj_align_to(s_pitch_lbl, s_att_meter, LV_ALIGN_OUT_BOTTOM_MID, -74, 2);
    s_roll_lbl = make_label(page, &lv_font_montserrat_18, COL_INFO);
    lv_obj_align_to(s_roll_lbl, s_att_meter, LV_ALIGN_OUT_BOTTOM_MID, 54, 2);

    s_batt_card = make_card(page, 58, 300, COL_AMBER);
    s_batt_line = make_label(s_batt_card, &lv_font_montserrat_14, COL_AMBER);
    lv_label_set_text(s_batt_line, "--.-V  SOC --%");
    lv_obj_set_width(s_batt_line, 148);
    lv_label_set_long_mode(s_batt_line, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_batt_line, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_batt_line, LV_ALIGN_TOP_MID, 0, 6);
    s_dev_batt = make_label(s_batt_card, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_dev_batt, "DEV --%");
    lv_obj_set_width(s_dev_batt, 148);
    lv_label_set_long_mode(s_dev_batt, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_dev_batt, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_dev_batt, LV_ALIGN_BOTTOM_MID, 0, -6);

    s_cvt_card = make_card(page, 240, 300, COL_INFO);
    s_cvt_line = make_label(s_cvt_card, &lv_font_montserrat_16, COL_OK);
    lv_label_set_text(s_cvt_line, "CVT --°C");
    lv_obj_set_width(s_cvt_line, 148);
    lv_label_set_long_mode(s_cvt_line, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_cvt_line, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_cvt_line, LV_ALIGN_TOP_MID, 0, 6);

    s_cvt_spd_line = make_label(s_cvt_card, &lv_font_montserrat_14, COL_WHITE);
    lv_label_set_text(s_cvt_spd_line, "SPD --");
    lv_obj_set_width(s_cvt_spd_line, 148);
    lv_label_set_long_mode(s_cvt_spd_line, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_cvt_spd_line, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_cvt_spd_line, LV_ALIGN_BOTTOM_MID, 0, -6);

    s_att_zero = lv_btn_create(page);
    lv_obj_set_size(s_att_zero, 88, 28);
    lv_obj_align(s_att_zero, LV_ALIGN_BOTTOM_MID, 0, -42);
    lv_obj_set_style_bg_color(s_att_zero, COL_CARD, 0);
    lv_obj_set_style_border_color(s_att_zero, COL_INFO, 0);
    lv_obj_set_style_border_width(s_att_zero, 2, 0);
    lv_obj_set_style_radius(s_att_zero, 14, 0);
    lv_obj_t *azl = lv_label_create(s_att_zero);
    lv_label_set_text(azl, "ZERO");
    lv_obj_set_style_text_color(azl, COL_WHITE, 0);
    lv_obj_set_style_text_font(azl, &lv_font_montserrat_14, 0);
    lv_obj_center(azl);
    lv_obj_add_event_cb(s_att_zero, on_att_zero, LV_EVENT_CLICKED, NULL);
}

static lv_color_t g_ball_color(float total_g)
{
    if (total_g >= 1.0f) {
        return COL_RED;
    }
    if (total_g >= 0.7f) {
        return COL_AMBER;
    }
    if (total_g >= 0.4f) {
        return COL_OK;
    }
    return s_theme.accent;
}

static void g_to_dial(float lat_g, float lon_g, lv_coord_t radius, lv_coord_t *dx, lv_coord_t *dy)
{
    float clat = lat_g;
    float clon = lon_g;
    if (!isfinite(clat)) {
        clat = 0.0f;
    }
    if (!isfinite(clon)) {
        clon = 0.0f;
    }
    koleos_imu_clamp_g(clat, clon, KOLEOS_IMU_DIAL_MAX_G, &clat, &clon);
    *dx = (lv_coord_t)((clat / KOLEOS_IMU_DIAL_MAX_G) * (float)radius);
    *dy = (lv_coord_t)((-clon / KOLEOS_IMU_DIAL_MAX_G) * (float)radius);
}

static void on_gm_draw(lv_event_t *e)
{
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    lv_obj_t *dial = lv_event_get_target(e);
    lv_area_t a;
    lv_obj_get_coords(dial, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);
    lv_coord_t r_outer = (lv_coord_t)((a.x2 - a.x1) / 2 - 4);

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.width = 2;
    arc.color = COL_SEC;
    arc.opa = LV_OPA_70;
    lv_point_t c = {cx, cy};
    lv_draw_arc(draw_ctx, &arc, &c, (uint16_t)r_outer, 0, 360);
    lv_draw_arc(draw_ctx, &arc, &c, (uint16_t)((r_outer * 2) / 3), 0, 360);
    lv_draw_arc(draw_ctx, &arc, &c, (uint16_t)(r_outer / 3), 0, 360);

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = COL_SEC;
    line.width = 1;
    line.opa = LV_OPA_50;
    lv_point_t h0 = {cx - r_outer, cy};
    lv_point_t h1 = {cx + r_outer, cy};
    lv_point_t v0 = {cx, cy - r_outer};
    lv_point_t v1 = {cx, cy + r_outer};
    lv_draw_line(draw_ctx, &line, &h0, &h1);
    lv_draw_line(draw_ctx, &line, &v0, &v1);
}

static void request_gmeter_zero(void)
{
    koleos_imu_request_tare();
    koleos_imu_request_reset_peaks();
#if CONFIG_KOLEOS_DEMO_MODE
    koleos_demo_reset_peaks();
#endif
    s_trail_n = 0;
}

static void on_gm_zero(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED || code == LV_EVENT_LONG_PRESSED) {
        request_gmeter_zero();
    }
}

static lv_obj_t *make_gm_mark(lv_obj_t *page, const char *text, lv_coord_t dx, lv_coord_t dy)
{
    lv_obj_t *lbl = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(lbl, text);
    lv_obj_align_to(lbl, s_gm_dial, LV_ALIGN_CENTER, dx, dy);
    return lbl;
}

static void build_p4(lv_obj_t *page)
{
    lv_obj_t *title = make_label(page, &lv_font_montserrat_14, COL_WHITE);
    lv_label_set_text(title, "G-METER");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    s_gm_total = make_label(page, &lv_font_montserrat_20, COL_INFO);
    lv_label_set_text(s_gm_total, "TOTAL --");
    lv_obj_align(s_gm_total, LV_ALIGN_TOP_MID, 0, 50);

    s_gm_dial = lv_obj_create(page);
    lv_obj_set_size(s_gm_dial, 268, 268);
    lv_obj_align(s_gm_dial, LV_ALIGN_CENTER, 0, 4);
    lv_obj_set_style_bg_color(s_gm_dial, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_gm_dial, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_gm_dial, 0, 0);
    lv_obj_set_style_pad_all(s_gm_dial, 0, 0);
    lv_obj_set_style_radius(s_gm_dial, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(s_gm_dial, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_gm_dial, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_gm_dial, on_gm_draw, LV_EVENT_DRAW_POST, NULL);
    lv_obj_add_event_cb(s_gm_dial, on_gm_zero, LV_EVENT_LONG_PRESSED, NULL);

    make_gm_mark(page, "ACCEL", 0, -108);
    make_gm_mark(page, "BRAKE", 0, 108);
    make_gm_mark(page, "L", -112, 0);
    make_gm_mark(page, "R", 112, 0);
    make_gm_mark(page, "0.5", 38, -38);
    make_gm_mark(page, "1.0", 62, -62);
    make_gm_mark(page, "1.5", 86, -86);

    for (int i = 0; i < 7; ++i) {
        s_gm_trail[i] = lv_obj_create(s_gm_dial);
        lv_obj_set_size(s_gm_trail[i], 8, 8);
        lv_obj_set_style_radius(s_gm_trail[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_gm_trail[i], COL_INFO, 0);
        lv_obj_set_style_bg_opa(s_gm_trail[i], LV_OPA_20, 0);
        lv_obj_set_style_border_width(s_gm_trail[i], 0, 0);
        lv_obj_clear_flag(s_gm_trail[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_gm_trail[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_gm_trail[i], LV_OBJ_FLAG_HIDDEN);
    }

    s_gm_ball = lv_obj_create(s_gm_dial);
    lv_obj_set_size(s_gm_ball, 22, 22);
    lv_obj_set_style_radius(s_gm_ball, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_gm_ball, COL_INFO, 0);
    lv_obj_set_style_bg_opa(s_gm_ball, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_gm_ball, COL_WHITE, 0);
    lv_obj_set_style_border_width(s_gm_ball, 2, 0);
    lv_obj_set_style_outline_color(s_gm_ball, COL_INFO, 0);
    lv_obj_set_style_outline_width(s_gm_ball, 3, 0);
    lv_obj_set_style_outline_opa(s_gm_ball, LV_OPA_70, 0);
    lv_obj_set_style_outline_pad(s_gm_ball, 1, 0);
    lv_obj_set_style_shadow_width(s_gm_ball, 0, 0);
    lv_obj_clear_flag(s_gm_ball, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_gm_ball, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(s_gm_ball, LV_ALIGN_CENTER, 0, 0);

    s_gm_lat = make_label(page, &lv_font_montserrat_14, COL_INFO);
    lv_label_set_text(s_gm_lat, "LAT --");
    lv_obj_align(s_gm_lat, LV_ALIGN_BOTTOM_LEFT, 78, -78);

    s_gm_lon = make_label(page, &lv_font_montserrat_14, COL_INFO);
    lv_label_set_text(s_gm_lon, "LON --");
    lv_obj_align(s_gm_lon, LV_ALIGN_BOTTOM_RIGHT, -78, -78);

    s_gm_peak = make_label(page, &lv_font_montserrat_14, COL_AMBER);
    lv_label_set_text(s_gm_peak, "PEAK --");
    lv_obj_align(s_gm_peak, LV_ALIGN_BOTTOM_MID, 0, -78);

    s_gm_zero = lv_btn_create(page);
    lv_obj_set_size(s_gm_zero, 88, 28);
    lv_obj_align(s_gm_zero, LV_ALIGN_BOTTOM_MID, 0, -42);
    lv_obj_set_style_bg_color(s_gm_zero, COL_CARD, 0);
    lv_obj_set_style_border_color(s_gm_zero, COL_INFO, 0);
    lv_obj_set_style_border_width(s_gm_zero, 2, 0);
    lv_obj_set_style_radius(s_gm_zero, 14, 0);
    lv_obj_t *zl = lv_label_create(s_gm_zero);
    lv_label_set_text(zl, "ZERO");
    lv_obj_set_style_text_color(zl, COL_WHITE, 0);
    lv_obj_set_style_text_font(zl, &lv_font_montserrat_14, 0);
    lv_obj_center(zl);
    lv_obj_add_event_cb(s_gm_zero, on_gm_zero, LV_EVENT_CLICKED, NULL);
}

static lv_obj_t *make_ota_btn(lv_obj_t *page, const char *text, lv_color_t accent,
                              lv_coord_t x, lv_coord_t y, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_btn_create(page);
    lv_obj_set_size(btn, 118, 42);
    lv_obj_align(btn, LV_ALIGN_TOP_MID, x, y);
    lv_obj_set_style_bg_color(btn, COL_CARD, 0);
    lv_obj_set_style_border_color(btn, accent, 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_color(lbl, accent, 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    return btn;
}

static void on_ota_src(lv_event_t *e)
{
    (void)e;
    koleos_ota_cycle_source();
}

static void on_ota_ap(lv_event_t *e)
{
    (void)e;
    koleos_ota_request_start_ap();
}

static void on_ota_url(lv_event_t *e)
{
    (void)e;
    koleos_ota_request_start_url();
}

static void on_ota_stop(lv_event_t *e)
{
    (void)e;
    koleos_ota_request_stop();
    if (s_root) {
        lv_obj_invalidate(s_root);
    }
}

static void on_can_log_toggle(lv_event_t *e)
{
    (void)e;
    if (koleos_can_log_is_active()) {
        koleos_can_log_request_stop();
    } else {
        (void)koleos_can_log_start();
    }
    koleos_board_play_shift_beep();
    if (s_root) {
        lv_obj_invalidate(s_root);
    }
}

static void on_ble_pair_click(lv_event_t *e)
{
    (void)e;
    koleos_ble_start_pair(60000u);
    koleos_board_play_shift_beep();
    if (s_root) {
        lv_obj_invalidate(s_root);
    }
}

static void on_ble_clear_click(lv_event_t *e)
{
    (void)e;
    koleos_ble_clear_bond();
    koleos_board_play_shift_beep();
    if (s_root) {
        lv_obj_invalidate(s_root);
    }
}

static void build_p5(lv_obj_t *page)
{
    lv_obj_t *title = make_label(page, &lv_font_montserrat_16, COL_WHITE);
    lv_label_set_text(title, "OTA UPDATE");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    s_ota_ver = make_label(page, &lv_font_montserrat_14, COL_SEC);
    {
        koleos_ota_snapshot_t init_ota;
        char ver_buf[64];
        koleos_ota_snapshot(&init_ota);
        const char *ver = init_ota.version[0] ? init_ota.version : "--";
        if (ver[0] == 'v' || ver[0] == 'V') {
            ver++;
        }
        snprintf(ver_buf, sizeof(ver_buf), "v%.31s - %.15s",
                 *ver ? ver : "--",
                 init_ota.slot[0] ? init_ota.slot : "ota_0");
        lv_label_set_text(s_ota_ver, ver_buf);
    }
    lv_obj_align(s_ota_ver, LV_ALIGN_TOP_MID, 0, 52);

    s_ota_badge = lv_obj_create(page);
    lv_obj_set_size(s_ota_badge, 168, 28);
    lv_obj_align(s_ota_badge, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_style_bg_color(s_ota_badge, COL_CARD, 0);
    lv_obj_set_style_border_color(s_ota_badge, COL_INFO, 0);
    lv_obj_set_style_border_width(s_ota_badge, 2, 0);
    lv_obj_set_style_radius(s_ota_badge, 14, 0);
    lv_obj_set_style_pad_all(s_ota_badge, 0, 0);
    lv_obj_clear_flag(s_ota_badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_ota_badge, LV_OBJ_FLAG_CLICKABLE);
    s_ota_status = make_label(s_ota_badge, &lv_font_montserrat_14, COL_INFO);
    lv_label_set_text(s_ota_status, "IDLE");
    lv_obj_center(s_ota_status);

    s_ota_info = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_ota_info, "Wi-Fi off");
    lv_obj_set_style_text_align(s_ota_info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_ota_info, 296);
    lv_label_set_long_mode(s_ota_info, LV_LABEL_LONG_DOT);
    lv_obj_align(s_ota_info, LV_ALIGN_TOP_MID, 0, 108);

    s_ota_ip = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_ota_ip, "IP: --");
    lv_obj_set_style_text_align(s_ota_ip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_ota_ip, 296);
    lv_obj_align(s_ota_ip, LV_ALIGN_TOP_MID, 0, 128);

    s_ota_bar = lv_bar_create(page);
    lv_obj_set_size(s_ota_bar, 240, 16);
    lv_obj_align(s_ota_bar, LV_ALIGN_TOP_MID, 0, 150);
    lv_bar_set_range(s_ota_bar, 0, 100);
    lv_bar_set_value(s_ota_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_ota_bar, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, COL_INFO, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ota_bar, 8, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ota_bar, 8, LV_PART_INDICATOR);

    s_ota_pct = make_label(page, &lv_font_montserrat_16, COL_WHITE);
    lv_label_set_text(s_ota_pct, "0%");
    lv_obj_align(s_ota_pct, LV_ALIGN_TOP_MID, 0, 172);

    s_ota_src = make_ota_btn(page, "SRC: AUTO (FALLBACK)", COL_INFO, 0, 194, on_ota_src);
    lv_obj_set_size(s_ota_src, 256, 32);
    lv_obj_set_style_radius(s_ota_src, 12, 0);

    s_ota_ap = make_ota_btn(page, "AP OTA", COL_INFO, -68, 234, on_ota_ap);
    lv_obj_set_size(s_ota_ap, 118, 36);
    s_ota_url = make_ota_btn(page, "URL OTA", COL_AMBER, 68, 234, on_ota_url);
    lv_obj_set_size(s_ota_url, 118, 36);
    s_ota_stop = make_ota_btn(page, "STOP", COL_SEC, -68, 276, on_ota_stop);
    lv_obj_set_size(s_ota_stop, 118, 36);
    s_can_log_btn = make_ota_btn(page, "CAN LOG", COL_AMBER, 68, 276, on_can_log_toggle);
    lv_obj_set_size(s_can_log_btn, 118, 36);

    s_can_log_info = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(s_can_log_info, "TEMP SWC LOG (SD)");
    lv_obj_align(s_can_log_info, LV_ALIGN_TOP_MID, 0, 316);

    s_ble_pair_btn = make_ota_btn(page, "BLE PAIR", COL_INFO, -48, 334, on_ble_pair_click);
    lv_obj_set_size(s_ble_pair_btn, 146, 32);
    lv_obj_set_style_radius(s_ble_pair_btn, 12, 0);

    s_ble_clear_btn = make_ota_btn(page, "UNPAIR", COL_SEC, 76, 334, on_ble_clear_click);
    lv_obj_set_size(s_ble_clear_btn, 86, 32);
    lv_obj_set_style_radius(s_ble_clear_btn, 12, 0);

    s_ota_rtc_lbl = make_label(page, &lv_font_montserrat_12, COL_AMBER);
    lv_label_set_text(s_ota_rtc_lbl, "TIME NOT SYNCED");
    lv_obj_align(s_ota_rtc_lbl, LV_ALIGN_TOP_MID, 0, 372);

    s_ota_rtc_val = make_label(page, &lv_font_montserrat_16, COL_AMBER);
    lv_label_set_text(s_ota_rtc_val, "----/--/-- --:--:--");
    lv_obj_align(s_ota_rtc_val, LV_ALIGN_TOP_MID, 0, 389);
}

static void on_fun_toggle(lv_event_t *e)
{
    (void)e;
    s_fun_mode = (s_fun_mode == KOLEOS_FUN_BUDDY) ? KOLEOS_FUN_HYDRO : KOLEOS_FUN_BUDDY;
    if (s_fun_buddy_grp) {
        set_obj_hidden(s_fun_buddy_grp, s_fun_mode != KOLEOS_FUN_BUDDY);
    }
    if (s_fun_hydro_grp) {
        set_obj_hidden(s_fun_hydro_grp, s_fun_mode != KOLEOS_FUN_HYDRO);
    }
    if (s_fun_title) {
        set_label_text(s_fun_title, s_fun_mode == KOLEOS_FUN_BUDDY ? "PONYO" : "HYDRO BALL");
    }
    if (s_fun_hint) {
        set_label_text(s_fun_hint,
                       s_fun_mode == KOLEOS_FUN_BUDDY ? "TAP PET - BADGE MODE" : "TAP SPLASH - BADGE MODE");
    }
}

static void on_orb_tap(lv_event_t *e)
{
    (void)e;
    if (s_fun_mode == KOLEOS_FUN_BUDDY) {
        koleos_companion_pet(&s_comp);
        if (s_fun_head) {
            lv_obj_invalidate(s_fun_head);
        }
    } else {
        koleos_companion_splash(&s_comp);
    }
}

static void draw_ponyo_heart(lv_draw_ctx_t *draw_ctx, lv_coord_t cx, lv_coord_t cy,
                             lv_coord_t r, lv_color_t col, lv_opa_t opa)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = col;
    dsc.bg_opa = opa;
    dsc.border_width = 0;
    dsc.radius = LV_RADIUS_CIRCLE;

    lv_area_t la = {(lv_coord_t)(cx - r * 2 + 1), (lv_coord_t)(cy - r),
                    (lv_coord_t)cx, (lv_coord_t)(cy + r - 1)};
    lv_area_t ra = {(lv_coord_t)cx, (lv_coord_t)(cy - r),
                    (lv_coord_t)(cx + r * 2 - 1), (lv_coord_t)(cy + r - 1)};
    lv_draw_rect(draw_ctx, &dsc, &la);
    lv_draw_rect(draw_ctx, &dsc, &ra);

    dsc.radius = 0;
    lv_point_t tri[3] = {
        {(lv_coord_t)(cx - r * 2 + 2), (lv_coord_t)(cy + 1)},
        {(lv_coord_t)(cx + r * 2 - 2), (lv_coord_t)(cy + 1)},
        {cx, (lv_coord_t)(cy + r * 2 + 2)},
    };
    lv_draw_polygon(draw_ctx, &dsc, tri, 3);
}

static void on_ponyo_fx_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx || s_fun_mode != KOLEOS_FUN_BUDDY) {
        return;
    }

    /*
     * obj->coords maps the 176x176 Miyazaki Ponyo sprite (scaled from 400x400, factor = 0.44).
     * Exact eye centers: L=(75, 58), R=(101, 57); mouth center: (88, 73).
     */
    lv_coord_t x0 = obj->coords.x1;
    lv_coord_t y0 = obj->coords.y1;
    lv_coord_t lx = (lv_coord_t)(x0 + 75);
    lv_coord_t rx = (lv_coord_t)(x0 + 101);
    lv_coord_t ey = (lv_coord_t)(y0 + 58);
    lv_coord_t mx = (lv_coord_t)(x0 + 88);
    lv_coord_t my = (lv_coord_t)(y0 + 73);

    lv_color_t ink = lv_color_hex(0x432012);
    lv_color_t skin = lv_color_hex(0xF2CAA6);

    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = ink;
    ln.width = 2;
    ln.opa = LV_OPA_COVER;
    ln.round_start = 1;
    ln.round_end = 1;

    if (s_comp.mood == KOLEOS_MOOD_SLEEPY) {
        /* Cover eyes with smooth skin patches and draw peaceful closed lashes */
        lv_draw_rect_dsc_t sk;
        lv_draw_rect_dsc_init(&sk);
        sk.bg_color = skin;
        sk.bg_opa = LV_OPA_COVER;
        sk.border_width = 0;
        sk.radius = LV_RADIUS_CIRCLE;
        lv_area_t el = {(lv_coord_t)(lx - 6), (lv_coord_t)(ey - 6),
                        (lv_coord_t)(lx + 6), (lv_coord_t)(ey + 6)};
        lv_area_t er = {(lv_coord_t)(rx - 6), (lv_coord_t)(ey - 6),
                        (lv_coord_t)(rx + 6), (lv_coord_t)(ey + 6)};
        lv_draw_rect(draw_ctx, &sk, &el);
        lv_draw_rect(draw_ctx, &sk, &er);

        lv_point_t lp[3] = {{(lv_coord_t)(lx - 5), (lv_coord_t)(ey - 1)},
                            {lx, (lv_coord_t)(ey + 2)},
                            {(lv_coord_t)(lx + 5), (lv_coord_t)(ey - 1)}};
        lv_point_t rp[3] = {{(lv_coord_t)(rx - 5), (lv_coord_t)(ey - 1)},
                            {rx, (lv_coord_t)(ey + 2)},
                            {(lv_coord_t)(rx + 5), (lv_coord_t)(ey - 1)}};
        lv_draw_line(draw_ctx, &ln, &lp[0], &lp[1]);
        lv_draw_line(draw_ctx, &ln, &lp[1], &lp[2]);
        lv_draw_line(draw_ctx, &ln, &rp[0], &rp[1]);
        lv_draw_line(draw_ctx, &ln, &rp[1], &rp[2]);

        /* Replace wide smile with tiny sleepy 'o' mouth and inflating cyan sleep bubble */
        lv_area_t ma = {(lv_coord_t)(mx - 17), (lv_coord_t)(my - 4),
                        (lv_coord_t)(mx + 17), (lv_coord_t)(my + 6)};
        lv_draw_rect(draw_ctx, &sk, &ma);

        lv_draw_rect_dsc_t sm;
        lv_draw_rect_dsc_init(&sm);
        sm.bg_color = lv_color_hex(0xFB7185);
        sm.bg_opa = LV_OPA_COVER;
        sm.border_color = ink;
        sm.border_width = 2;
        sm.radius = LV_RADIUS_CIRCLE;
        lv_area_t sma = {(lv_coord_t)(mx - 3), (lv_coord_t)(my - 2),
                         (lv_coord_t)(mx + 3), (lv_coord_t)(my + 4)};
        lv_draw_rect(draw_ctx, &sm, &sma);

        lv_coord_t br = (lv_coord_t)(4 + lroundf((sinf(s_comp.wave_phase * 0.9f) + 1.0f) * 2.8f));
        lv_draw_rect_dsc_t sb;
        lv_draw_rect_dsc_init(&sb);
        sb.bg_color = lv_color_hex(0xBAE6FD);
        sb.bg_opa = LV_OPA_70;
        sb.border_color = lv_color_hex(0x38BDF8);
        sb.border_width = 2;
        sb.radius = LV_RADIUS_CIRCLE;
        lv_area_t sba = {(lv_coord_t)(mx + 3), (lv_coord_t)(my - 2),
                         (lv_coord_t)(mx + 3 + br * 2), (lv_coord_t)(my - 2 + br * 2)};
        lv_draw_rect(draw_ctx, &sb, &sba);
    } else if (s_comp.mood == KOLEOS_MOOD_HAPPY) {
        /* Floating hearts around joyful Miyazaki Ponyo */
        float lift = (1.55f - s_comp.pet_sec) * 16.0f;
        lv_opa_t hopa = (s_comp.pet_sec > 0.35f) ? LV_OPA_COVER : LV_OPA_60;
        draw_ponyo_heart(draw_ctx, (lv_coord_t)(x0 + 20), (lv_coord_t)(y0 + 34 - (lv_coord_t)lift),
                         5, lv_color_hex(0xFB7185), hopa);
        draw_ponyo_heart(draw_ctx, (lv_coord_t)(x0 + 156), (lv_coord_t)(y0 + 28 - (lv_coord_t)(lift * 0.7f)),
                         4, lv_color_hex(0xF472B6), hopa);
    } else if (s_comp.mood == KOLEOS_MOOD_BRAKE) {
        /* Surprised 'o' mouth, worried brows, and red alert exclamation mark */
        lv_draw_rect_dsc_t sk;
        lv_draw_rect_dsc_init(&sk);
        sk.bg_color = skin;
        sk.bg_opa = LV_OPA_COVER;
        sk.border_width = 0;
        sk.radius = LV_RADIUS_CIRCLE;
        lv_area_t ma = {(lv_coord_t)(mx - 17), (lv_coord_t)(my - 4),
                        (lv_coord_t)(mx + 17), (lv_coord_t)(my + 6)};
        lv_draw_rect(draw_ctx, &sk, &ma);

        lv_draw_rect_dsc_t om;
        lv_draw_rect_dsc_init(&om);
        om.bg_color = lv_color_hex(0x991B1B);
        om.bg_opa = LV_OPA_COVER;
        om.border_color = ink;
        om.border_width = 2;
        om.radius = LV_RADIUS_CIRCLE;
        lv_area_t oma = {(lv_coord_t)(mx - 3), (lv_coord_t)(my - 2),
                         (lv_coord_t)(mx + 4), (lv_coord_t)(my + 5)};
        lv_draw_rect(draw_ctx, &om, &oma);

        lv_point_t bl0 = {(lv_coord_t)(lx - 5), (lv_coord_t)(ey - 10)};
        lv_point_t bl1 = {(lv_coord_t)(lx + 4), (lv_coord_t)(ey - 12)};
        lv_point_t br0 = {(lv_coord_t)(rx - 4), (lv_coord_t)(ey - 12)};
        lv_point_t br1 = {(lv_coord_t)(rx + 5), (lv_coord_t)(ey - 10)};
        lv_draw_line(draw_ctx, &ln, &bl0, &bl1);
        lv_draw_line(draw_ctx, &ln, &br0, &br1);

        lv_draw_rect_dsc_t ex;
        lv_draw_rect_dsc_init(&ex);
        ex.bg_color = COL_RED;
        ex.bg_opa = LV_OPA_COVER;
        ex.radius = 2;
        lv_area_t bar = {(lv_coord_t)(x0 + 150), (lv_coord_t)(y0 + 16),
                         (lv_coord_t)(x0 + 156), (lv_coord_t)(y0 + 32)};
        lv_area_t dot = {(lv_coord_t)(x0 + 150), (lv_coord_t)(y0 + 36),
                         (lv_coord_t)(x0 + 156), (lv_coord_t)(y0 + 42)};
        lv_draw_rect(draw_ctx, &ex, &bar);
        lv_draw_rect(draw_ctx, &ex, &dot);
    } else if (s_comp.mood == KOLEOS_MOOD_CRUISE) {
        /* Cool dark rounded sunglasses + glare shifting subtly with G-force gaze */
        lv_draw_rect_dsc_t sh;
        lv_draw_rect_dsc_init(&sh);
        sh.bg_color = lv_color_hex(0x0F172A);
        sh.bg_opa = LV_OPA_COVER;
        sh.border_color = ink;
        sh.border_width = 2;
        sh.radius = 5;
        lv_area_t l_lens = {(lv_coord_t)(lx - 10), (lv_coord_t)(ey - 6),
                            (lv_coord_t)(lx + 9), (lv_coord_t)(ey + 6)};
        lv_area_t r_lens = {(lv_coord_t)(rx - 9), (lv_coord_t)(ey - 6),
                            (lv_coord_t)(rx + 10), (lv_coord_t)(ey + 6)};
        lv_draw_rect(draw_ctx, &sh, &l_lens);
        lv_draw_rect(draw_ctx, &sh, &r_lens);

        lv_point_t br_l = {(lv_coord_t)(lx + 9), (lv_coord_t)(ey - 2)};
        lv_point_t br_r = {(lv_coord_t)(rx - 9), (lv_coord_t)(ey - 2)};
        lv_draw_line(draw_ctx, &ln, &br_l, &br_r);

        lv_draw_line_dsc_t gln;
        lv_draw_line_dsc_init(&gln);
        gln.color = COL_WHITE;
        gln.width = 2;
        gln.opa = LV_OPA_70;
        gln.round_start = 1;
        gln.round_end = 1;
        lv_coord_t sg = (lv_coord_t)lroundf(s_comp.look_x * 1.2f);
        lv_point_t gl0 = {(lv_coord_t)(lx - 4 + sg), (lv_coord_t)(ey + 2)};
        lv_point_t gl1 = {(lv_coord_t)(lx + sg), (lv_coord_t)(ey - 3)};
        lv_point_t gr0 = {(lv_coord_t)(rx - 4 + sg), (lv_coord_t)(ey + 2)};
        lv_point_t gr1 = {(lv_coord_t)(rx + sg), (lv_coord_t)(ey - 3)};
        lv_draw_line(draw_ctx, &gln, &gl0, &gl1);
        lv_draw_line(draw_ctx, &gln, &gr0, &gr1);
    } else if (s_comp.mood == KOLEOS_MOOD_SPORT) {
        /* Determined angled anime brows and glowing amber speed lines */
        lv_point_t bl0 = {(lv_coord_t)(lx - 6), (lv_coord_t)(ey - 11)};
        lv_point_t bl1 = {(lv_coord_t)(lx + 5), (lv_coord_t)(ey - 8)};
        lv_point_t br0 = {(lv_coord_t)(rx - 5), (lv_coord_t)(ey - 8)};
        lv_point_t br1 = {(lv_coord_t)(rx + 6), (lv_coord_t)(ey - 11)};
        lv_draw_line(draw_ctx, &ln, &bl0, &bl1);
        lv_draw_line(draw_ctx, &ln, &br0, &br1);

        lv_draw_line_dsc_t sp;
        lv_draw_line_dsc_init(&sp);
        sp.color = COL_AMBER;
        sp.width = 2;
        sp.opa = LV_OPA_80;
        sp.round_start = 1;
        sp.round_end = 1;
        lv_point_t s0 = {(lv_coord_t)(x0 + 4), (lv_coord_t)(ey - 6)};
        lv_point_t s1 = {(lv_coord_t)(x0 + 18), (lv_coord_t)(ey - 6)};
        lv_point_t s2 = {(lv_coord_t)(x0 + 158), (lv_coord_t)(ey - 6)};
        lv_point_t s3 = {(lv_coord_t)(x0 + 172), (lv_coord_t)(ey - 6)};
        lv_draw_line(draw_ctx, &sp, &s0, &s1);
        lv_draw_line(draw_ctx, &sp, &s2, &s3);
    } else if (s_comp.blinking) {
        /* Natural skin-matched eye blink in CALM mood */
        lv_draw_rect_dsc_t sk;
        lv_draw_rect_dsc_init(&sk);
        sk.bg_color = skin;
        sk.bg_opa = LV_OPA_COVER;
        sk.border_width = 0;
        sk.radius = LV_RADIUS_CIRCLE;
        lv_area_t el = {(lv_coord_t)(lx - 6), (lv_coord_t)(ey - 6),
                        (lv_coord_t)(lx + 6), (lv_coord_t)(ey + 6)};
        lv_area_t er = {(lv_coord_t)(rx - 6), (lv_coord_t)(ey - 6),
                        (lv_coord_t)(rx + 6), (lv_coord_t)(ey + 6)};
        lv_draw_rect(draw_ctx, &sk, &el);
        lv_draw_rect(draw_ctx, &sk, &er);

        lv_point_t lp[3] = {{(lv_coord_t)(lx - 5), (lv_coord_t)(ey - 1)},
                            {lx, (lv_coord_t)(ey + 2)},
                            {(lv_coord_t)(lx + 5), (lv_coord_t)(ey - 1)}};
        lv_point_t rp[3] = {{(lv_coord_t)(rx - 5), (lv_coord_t)(ey - 1)},
                            {rx, (lv_coord_t)(ey + 2)},
                            {(lv_coord_t)(rx + 5), (lv_coord_t)(ey - 1)}};
        lv_draw_line(draw_ctx, &ln, &lp[0], &lp[1]);
        lv_draw_line(draw_ctx, &ln, &lp[1], &lp[2]);
        lv_draw_line(draw_ctx, &ln, &rp[0], &rp[1]);
        lv_draw_line(draw_ctx, &ln, &rp[1], &rp[2]);
    }
}

static void build_p6(lv_obj_t *page)
{
    koleos_companion_init(&s_comp);

    s_fun_title = make_label(page, &lv_font_montserrat_16, COL_WHITE);
    lv_label_set_text(s_fun_title, "PONYO");
    lv_obj_align(s_fun_title, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_add_flag(s_fun_title, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_fun_title, on_fun_toggle, LV_EVENT_CLICKED, NULL);

    s_fun_orb = lv_obj_create(page);
    lv_obj_set_size(s_fun_orb, 248, 248);
    lv_obj_align(s_fun_orb, LV_ALIGN_CENTER, 0, -6);
    lv_obj_set_style_bg_color(s_fun_orb, COL_CARD, 0);
    lv_obj_set_style_bg_opa(s_fun_orb, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_fun_orb, COL_INFO, 0);
    lv_obj_set_style_border_width(s_fun_orb, 3, 0);
    lv_obj_set_style_radius(s_fun_orb, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(s_fun_orb, 0, 0);
    lv_obj_set_style_clip_corner(s_fun_orb, true, 0);
    lv_obj_clear_flag(s_fun_orb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_fun_orb, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_fun_orb, on_orb_tap, LV_EVENT_CLICKED, NULL);

    /* PONYO cartoon sprite mascot group */
    s_fun_buddy_grp = lv_obj_create(s_fun_orb);
    lv_obj_set_size(s_fun_buddy_grp, 248, 248);
    lv_obj_center(s_fun_buddy_grp);
    style_plain(s_fun_buddy_grp);
    lv_obj_set_style_bg_opa(s_fun_buddy_grp, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_fun_buddy_grp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_fun_buddy_grp, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 3; ++i) {
        static const lv_coord_t sbsz[3] = {12, 9, 6};
        static const lv_coord_t sbx[3] = {-78, 80, 66};
        static const lv_coord_t sby[3] = {-44, -30, -68};
        s_fun_sea_bubble[i] = lv_obj_create(s_fun_buddy_grp);
        lv_obj_set_size(s_fun_sea_bubble[i], sbsz[i], sbsz[i]);
        lv_obj_set_style_radius(s_fun_sea_bubble[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_fun_sea_bubble[i], lv_color_hex(0x7DD3FC), 0);
        lv_obj_set_style_bg_opa(s_fun_sea_bubble[i], LV_OPA_30, 0);
        lv_obj_set_style_border_color(s_fun_sea_bubble[i], lv_color_hex(0xBAE6FD), 0);
        lv_obj_set_style_border_width(s_fun_sea_bubble[i], 1, 0);
        lv_obj_clear_flag(s_fun_sea_bubble[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_fun_sea_bubble[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_fun_sea_bubble[i], LV_ALIGN_CENTER, sbx[i], sby[i]);
    }

    s_fun_head = lv_img_create(s_fun_buddy_grp);
    lv_img_set_src(s_fun_head, &koleos_ponyo_img);
    lv_obj_clear_flag(s_fun_head, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(s_fun_head, LV_ALIGN_CENTER, 0, 2);
    lv_obj_add_event_cb(s_fun_head, on_ponyo_fx_draw, LV_EVENT_DRAW_POST, NULL);

    s_fun_zz = make_label(s_fun_buddy_grp, &lv_font_montserrat_16, COL_AMBER);
    lv_label_set_text(s_fun_zz, "zZ");
    lv_obj_align(s_fun_zz, LV_ALIGN_CENTER, 66, -68);
    set_obj_hidden(s_fun_zz, true);

    /* HYDRO liquid water ball group (toggled on orb tap) */
    s_fun_hydro_grp = lv_obj_create(s_fun_orb);
    lv_obj_set_size(s_fun_hydro_grp, 248, 248);
    lv_obj_center(s_fun_hydro_grp);
    style_plain(s_fun_hydro_grp);
    lv_obj_set_style_bg_opa(s_fun_hydro_grp, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_fun_hydro_grp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_fun_hydro_grp, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_fun_hydro_grp, LV_OBJ_FLAG_HIDDEN);

    s_fun_wave_line = lv_line_create(s_fun_hydro_grp);
    lv_obj_set_style_line_color(s_fun_wave_line, COL_INFO, 0);
    lv_obj_set_style_line_width(s_fun_wave_line, 4, 0);
    lv_obj_set_style_line_rounded(s_fun_wave_line, true, 0);
    lv_obj_clear_flag(s_fun_wave_line, LV_OBJ_FLAG_CLICKABLE);

    for (int i = 0; i < 3; ++i) {
        static const lv_coord_t bsz[3] = {16, 11, 8};
        s_fun_bubble[i] = lv_obj_create(s_fun_hydro_grp);
        lv_obj_set_size(s_fun_bubble[i], bsz[i], bsz[i]);
        lv_obj_set_style_radius(s_fun_bubble[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_fun_bubble[i], COL_WHITE, 0);
        lv_obj_set_style_bg_opa(s_fun_bubble[i], LV_OPA_40, 0);
        lv_obj_set_style_border_width(s_fun_bubble[i], 0, 0);
        lv_obj_clear_flag(s_fun_bubble[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_fun_bubble[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_fun_bubble[i], LV_ALIGN_CENTER, (lv_coord_t)((i - 1) * 34), 38 + i * 10);
    }

    s_fun_badge = lv_obj_create(page);
    lv_obj_set_size(s_fun_badge, 140, 32);
    lv_obj_align(s_fun_badge, LV_ALIGN_BOTTOM_MID, 0, -68);
    lv_obj_set_style_bg_color(s_fun_badge, COL_CARD, 0);
    lv_obj_set_style_border_color(s_fun_badge, COL_INFO, 0);
    lv_obj_set_style_border_width(s_fun_badge, 2, 0);
    lv_obj_set_style_radius(s_fun_badge, 16, 0);
    lv_obj_set_style_pad_all(s_fun_badge, 0, 0);
    lv_obj_clear_flag(s_fun_badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_fun_badge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_fun_badge, on_fun_toggle, LV_EVENT_CLICKED, NULL);
    s_fun_mood = make_label(s_fun_badge, &lv_font_montserrat_14, COL_WHITE);
    lv_label_set_text(s_fun_mood, "CALM");
    lv_obj_center(s_fun_mood);

    s_fun_hint = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(s_fun_hint, "TAP PET - BADGE MODE");
    lv_obj_align(s_fun_hint, LV_ALIGN_BOTTOM_MID, 0, -42);
}

static void update_p6(const vehicle_telemetry_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = (s_fun_last_ms == 0) ? 0.03f : ((float)(now - s_fun_last_ms) / 1000.0f);
    s_fun_last_ms = now;
    if (dt < 0.005f || dt > 0.25f) {
        dt = 0.03f;
    }
    float spd = t->speed_kmh.valid ? t->speed_kmh.value : 0.0f;
    koleos_companion_step(&s_comp, dt, t->lat_g, t->lon_g, spd, t->imu_valid);

    lv_color_t mc = s_theme.accent;
    if (s_comp.mood == KOLEOS_MOOD_BRAKE) {
        mc = COL_RED;
    } else if (s_comp.mood == KOLEOS_MOOD_HAPPY) {
        mc = lv_color_hex(0xFB7185);
    } else if (s_comp.mood == KOLEOS_MOOD_SPORT) {
        mc = COL_AMBER;
    } else if (s_comp.mood == KOLEOS_MOOD_SLEEPY) {
        mc = COL_SEC;
    }
    set_label_text(s_fun_mood, koleos_mood_label(s_comp.mood));
    set_text_color(s_fun_mood, mc);
    set_border_color(s_fun_badge, mc);

    if (s_fun_mode == KOLEOS_FUN_BUDDY) {
        float breath = sinf(s_comp.wave_phase * (s_comp.mood == KOLEOS_MOOD_SPORT ? 1.4f : 0.8f)) *
                       (s_comp.mood == KOLEOS_MOOD_SPORT ? 3.5f : 2.0f);
        float wig = (s_comp.pet_sec > 0.0f) ? (sinf(s_comp.pet_sec * 20.0f) * 5.0f) : 0.0f;
        lv_coord_t bx = (lv_coord_t)lroundf(s_comp.x * 24.0f + wig);
        lv_coord_t by = (lv_coord_t)lroundf(s_comp.y * 14.0f + s_comp.hop_y * 22.0f + breath);
        lv_obj_align(s_fun_head, LV_ALIGN_CENTER, bx, (lv_coord_t)(2 + by));
        lv_obj_set_style_img_opa(s_fun_head,
                                 (s_comp.mood == KOLEOS_MOOD_SLEEPY) ? LV_OPA_80 : LV_OPA_COVER, 0);
        lv_obj_invalidate(s_fun_head);
        set_border_color(s_fun_orb, mc);
        {
            static const lv_coord_t sbx[3] = {-78, 80, 66};
            static const lv_coord_t sby[3] = {-44, -30, -68};
            for (int i = 0; i < 3; ++i) {
                if (s_fun_sea_bubble[i]) {
                    lv_coord_t sy = (lv_coord_t)(sby[i] + lroundf(sinf(s_comp.wave_phase * (0.8f + i * 0.2f)) * 5.0f));
                    lv_obj_align(s_fun_sea_bubble[i], LV_ALIGN_CENTER, (lv_coord_t)(sbx[i] + bx / 4), sy);
                }
            }
        }
        if (s_fun_zz) {
            set_obj_hidden(s_fun_zz, s_comp.mood != KOLEOS_MOOD_SLEEPY);
            lv_obj_align(s_fun_zz, LV_ALIGN_CENTER, (lv_coord_t)(bx + 66),
                         (lv_coord_t)(by - 68 + (lv_coord_t)(sinf(s_comp.wave_phase) * 5.0f)));
        }
    } else {
        float slope = tanf(s_comp.slosh_deg * (float)(3.14159265 / 180.0));
        lv_coord_t base_y = (lv_coord_t)(124 + lroundf(s_comp.y * 28.0f));
        for (int i = 0; i < 17; ++i) {
            float u = (float)i / 16.0f;
            float px = 12.0f + u * 224.0f;
            float dx = px - 124.0f;
            float wave = sinf(u * 6.28318f + s_comp.wave_phase) *
                         (5.0f + fabsf(s_comp.slosh_vel) * 0.25f);
            float py = (float)base_y + dx * slope * 0.72f + wave;
            if (py < 24.0f) {
                py = 24.0f;
            }
            if (py > 224.0f) {
                py = 224.0f;
            }
            s_fun_wave_pts[i].x = (lv_coord_t)lroundf(px);
            s_fun_wave_pts[i].y = (lv_coord_t)lroundf(py);
        }
        lv_line_set_points(s_fun_wave_line, s_fun_wave_pts, 17);
        lv_obj_set_style_line_color(s_fun_wave_line, mc, 0);
        for (int i = 0; i < 3; ++i) {
            float ph = s_comp.wave_phase + (float)i * 2.1f;
            lv_coord_t ox = (lv_coord_t)lroundf(s_comp.x * (24.0f + i * 10.0f) + (i - 1) * 34);
            lv_coord_t oy = (lv_coord_t)lroundf(38.0f + i * 14.0f + sinf(ph) * 9.0f + s_comp.y * 18.0f);
            lv_obj_align(s_fun_bubble[i], LV_ALIGN_CENTER, ox, oy);
        }
    }
}

static void finish_boot_anim(void)
{
    if (atomic_load(&s_boot_done)) {
        return;
    }
    atomic_store(&s_boot_done, true);
    koleos_board_play_boot_chime();
    if (s_boot_bg) {
        set_obj_hidden(s_boot_bg, true);
    }
    if (s_boot_img) {
        lv_obj_del(s_boot_img);
        s_boot_img = NULL;
    }
    memset(&s_boot_img_dsc, 0, sizeof(s_boot_img_dsc));
    /* Release optional SD boot animation PSRAM buffer right after 3.0s splash. */
    koleos_board_free_boot_anim(&s_boot_anim);
}

static void on_boot_skip(lv_event_t *e)
{
    (void)e;
    finish_boot_anim();
}

/* Official 2021 Renault Nouvel'R emblem (24x24 viewBox, centered at 12,12),
 * decomposed into 10 strictly convex quads (5 per interlocking ribbon) so
 * LVGL 8.4 lv_draw_polygon renders razor-sharp flat ribbons with 0 KB PSRAM. */
static void draw_nouvel_r_emblem(lv_obj_t *obj, lv_draw_ctx_t *draw_ctx,
                                 uint8_t scale_pct, uint8_t opa, float glint_pos)
{
    static const float k_quads[10][4][2] = {
        /* Ribbon A (left interlocking loop) */
        {{ 9.270f,  0.000f}, {11.096f,  0.000f}, { 4.690f, 11.990f}, { 2.882f, 11.990f}},
        {{ 2.882f, 11.990f}, { 4.690f, 11.990f}, {10.172f, 22.273f}, { 9.269f, 24.000f}},
        {{ 9.269f, 24.000f}, {10.172f, 22.273f}, {11.076f, 24.000f}, {10.1725f, 24.000f}},
        {{10.172f, 22.273f}, {15.655f, 11.990f}, {17.463f, 11.990f}, {11.076f, 24.000f}},
        {{15.655f, 11.990f}, {12.442f,  6.005f}, {13.366f,  4.298f}, {17.463f, 11.990f}},
        /* Ribbon B (right interlocking loop, 180-deg symmetric) */
        {{14.711f, 24.000f}, {12.904f, 24.000f}, {19.290f, 11.990f}, {21.118f, 11.990f}},
        {{21.118f, 11.990f}, {19.290f, 11.990f}, {13.808f,  1.727f}, {14.711f,  0.000f}},
        {{14.711f,  0.000f}, {13.808f,  1.727f}, {12.904f,  0.000f}, {13.8075f,  0.000f}},
        {{13.808f,  1.727f}, { 8.345f, 11.990f}, { 6.517f, 11.990f}, {12.904f,  0.000f}},
        {{ 8.345f, 11.990f}, {11.538f, 17.995f}, {10.634f, 19.702f}, { 6.517f, 11.990f}},
    };
    if (!obj || !draw_ctx || opa == 0u) {
        return;
    }

    float cx = (float)(obj->coords.x1 + obj->coords.x2) * 0.5f;
    float cy = (float)(obj->coords.y1 + obj->coords.y2) * 0.5f;
    float k = 5.4f * ((float)scale_pct / 100.0f);
    lv_color_t base_col = lv_color_make(0xD8, 0xDF, 0xEA);
    bool glint_on = (glint_pos > -0.95f && glint_pos < 0.95f);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;

    for (int i = 0; i < 10; ++i) {
        lv_point_t pts[4];
        float avg_x = 0.0f;
        for (int v = 0; v < 4; ++v) {
            float sx = k_quads[i][v][0] - 12.0f;
            float sy = k_quads[i][v][1] - 12.0f;
            avg_x += sx;
            pts[v].x = (lv_coord_t)lroundf(cx + sx * k);
            pts[v].y = (lv_coord_t)lroundf(cy + sy * k);
        }
        lv_color_t col = base_col;
        if (glint_on) {
            float nx = (avg_x * 0.25f) / 9.2f;
            float dist = fabsf(nx - glint_pos);
            if (dist < 0.65f) {
                float mix = (1.0f - dist / 0.65f);
                col = lv_color_mix(COL_WHITE, base_col, (uint8_t)lroundf(mix * 255.0f));
            }
        }
        if (opa < 255u) {
            col = lv_color_mix(col, COL_BG, opa);
        }
        dsc.bg_color = col;
        lv_draw_polygon(draw_ctx, &dsc, pts, 4);
    }
}

static void on_boot_logo_draw(lv_event_t *e)
{
    draw_nouvel_r_emblem(lv_event_get_target(e), lv_event_get_draw_ctx(e),
                         s_boot_scale_pct, s_boot_logo_opa, s_boot_glint_pos);
}

static void on_fade_logo_draw(lv_event_t *e)
{
    draw_nouvel_r_emblem(lv_event_get_target(e), lv_event_get_draw_ctx(e),
                         s_fade_scale_pct, s_fade_logo_opa, -1.0f);
}

static void build_boot_overlay(lv_obj_t *parent)
{
    atomic_store(&s_boot_done, false);
    s_boot_start_ms = lv_tick_get();
    s_boot_scale_pct = 68u;
    s_boot_logo_opa = 255u;
    s_boot_glint_pos = -1.0f;

    s_boot_bg = lv_obj_create(parent);
    lv_obj_set_size(s_boot_bg, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_boot_bg);
    lv_obj_set_style_bg_color(s_boot_bg, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_boot_bg, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_boot_bg, 0, 0);
    lv_obj_set_style_pad_all(s_boot_bg, 0, 0);
    lv_obj_clear_flag(s_boot_bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_boot_bg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_boot_bg, on_boot_skip, LV_EVENT_CLICKED, NULL);

    /* Optional SD card /sdcard/boot.kba playback (loaded into PSRAM, unmounted immediately) */
    if (koleos_board_load_boot_anim(&s_boot_anim) && s_boot_anim.frames != NULL) {
        memset(&s_boot_img_dsc, 0, sizeof(s_boot_img_dsc));
        s_boot_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
        s_boot_img_dsc.header.w = s_boot_anim.header.width;
        s_boot_img_dsc.header.h = s_boot_anim.header.height;
        s_boot_img_dsc.data_size = s_boot_anim.header.frame_bytes;
        s_boot_img_dsc.data = s_boot_anim.frames;
        s_boot_img = lv_img_create(s_boot_bg);
        lv_img_set_src(s_boot_img, &s_boot_img_dsc);
        lv_obj_center(s_boot_img);
        return;
    }

    /* Default crisp procedural 3.0s Renault Nouvel'R welcome animation (0 KB extra PSRAM) */
    s_boot_ring = make_arc(s_boot_bg, 326, 0, 360, COL_TRACK, COL_INFO, 8);
    lv_arc_set_rotation(s_boot_ring, 270);
    lv_arc_set_range(s_boot_ring, 0, 100);
    lv_arc_set_value(s_boot_ring, 0);
    lv_obj_clear_flag(s_boot_ring, LV_OBJ_FLAG_CLICKABLE);

    s_boot_logo = lv_obj_create(s_boot_bg);
    lv_obj_set_size(s_boot_logo, 148, 160);
    lv_obj_align(s_boot_logo, LV_ALIGN_CENTER, 0, -24);
    style_plain(s_boot_logo);
    lv_obj_set_style_bg_opa(s_boot_logo, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_boot_logo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_boot_logo, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_boot_logo, on_boot_logo_draw, LV_EVENT_DRAW_MAIN, NULL);

    s_boot_title = make_label(s_boot_bg, &lv_font_montserrat_28, COL_WHITE);
    lv_label_set_text(s_boot_title, "KOLEOS II");
    lv_obj_set_style_opa(s_boot_title, LV_OPA_TRANSP, 0);
    lv_obj_align(s_boot_title, LV_ALIGN_CENTER, 0, 88);

    s_boot_sub = make_label(s_boot_bg, &lv_font_montserrat_14, COL_INFO);
    lv_label_set_text(s_boot_sub, "CMF1 - 2.0L");
    lv_obj_set_style_opa(s_boot_sub, LV_OPA_TRANSP, 0);
    lv_obj_align(s_boot_sub, LV_ALIGN_CENTER, 0, 118);
}

static void update_boot_anim(void)
{
    koleos_boot_state_t bs;
    uint32_t elapsed = lv_tick_get() - s_boot_start_ms;
    if (atomic_load(&s_boot_done) || !s_boot_bg) {
        return;
    }
    koleos_boot_eval(elapsed, &bs);
    if (!bs.active) {
        finish_boot_anim();
        return;
    }
    lv_obj_set_style_bg_opa(s_boot_bg, bs.overlay_opa, 0);

    if (s_boot_img && s_boot_anim.frames != NULL && s_boot_anim.header.frame_count > 0) {
        uint32_t idx = (elapsed * s_boot_anim.header.fps) / 1000u;
        if (idx >= s_boot_anim.header.frame_count) {
            idx = (uint32_t)(s_boot_anim.header.frame_count - 1u);
        }
        s_boot_img_dsc.data = s_boot_anim.frames + (idx * s_boot_anim.header.frame_bytes);
        lv_img_set_src(s_boot_img, &s_boot_img_dsc);
        lv_obj_set_style_img_opa(s_boot_img, bs.overlay_opa, 0);
        return;
    }

    if (s_boot_ring) {
        lv_arc_set_value(s_boot_ring, bs.ring_pct);
        lv_obj_set_style_opa(s_boot_ring, bs.overlay_opa, 0);
    }
    if (s_boot_logo) {
        s_boot_scale_pct = bs.scale_pct;
        s_boot_logo_opa = bs.overlay_opa;
        s_boot_glint_pos = bs.glint_pos;
        lv_obj_invalidate(s_boot_logo);
    }
    if (s_boot_title) {
        uint8_t opa = (uint8_t)(((uint32_t)bs.text_opa * (uint32_t)bs.overlay_opa) / 255u);
        lv_obj_set_style_opa(s_boot_title, opa, 0);
    }
    if (s_boot_sub) {
        uint8_t opa = (uint8_t)(((uint32_t)bs.text_opa * (uint32_t)bs.overlay_opa) / 255u);
        lv_obj_set_style_opa(s_boot_sub, opa, 0);
    }
}

static lv_color_t ota_state_color(koleos_ota_state_t state)
{
    switch (state) {
    case KOLEOS_OTA_AP_READY:
    case KOLEOS_OTA_DONE:
        return COL_OK;
    case KOLEOS_OTA_CONNECTING:
    case KOLEOS_OTA_DOWNLOADING:
    case KOLEOS_OTA_STARTING:
        return COL_AMBER;
    case KOLEOS_OTA_FLASHING:
    case KOLEOS_OTA_REBOOTING:
        return s_theme.accent;
    case KOLEOS_OTA_ERROR:
        return COL_RED;
    case KOLEOS_OTA_IDLE:
    default:
        return COL_SEC;
    }
}

static void update_p5(const koleos_ota_snapshot_t *ota, const char *rtc_time_str)
{
    char buf[64];
    lv_color_t color;
    if (ota == NULL) {
        return;
    }
    const char *ver = ota->version[0] ? ota->version : "--";
    if (ver[0] == 'v' || ver[0] == 'V') {
        ver++;
    }
    snprintf(buf, sizeof(buf), "v%.31s - %.15s",
             *ver ? ver : "--",
             ota->slot[0] ? ota->slot : "ota_0");
    set_label_text(s_ota_ver, buf);

    color = ota_state_color(ota->state);
    set_label_text(s_ota_status, koleos_ota_state_label(ota->state));
    set_text_color(s_ota_status, color);
    set_border_color(s_ota_badge, color);

    if (ota->info[0] != '\0') {
        set_label_text(s_ota_info, ota->info);
    } else {
        set_label_text(s_ota_info, "Wi-Fi off");
    }
    set_text_color(s_ota_info, ota->wifi_on ? s_theme.accent : COL_SEC);

    if (s_ota_ip) {
        if (ota->wifi_on && ota->ip[0] != '\0') {
            snprintf(buf, sizeof(buf), "IP: %.15s", ota->ip);
            set_label_text(s_ota_ip, buf);
            set_text_color(s_ota_ip, COL_OK);
        } else {
            set_label_text(s_ota_ip, "IP: --");
            set_text_color(s_ota_ip, COL_SEC);
        }
    }

    if (lv_bar_get_value(s_ota_bar) != (int32_t)ota->progress) {
        lv_bar_set_value(s_ota_bar, ota->progress, LV_ANIM_OFF);
    }
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)ota->progress);
    set_label_text(s_ota_pct, buf);

    if (s_ota_src) {
        if (ota->source == KOLEOS_OTA_SRC_AUTO) {
            snprintf(buf, sizeof(buf), "SRC: AUTO (FALLBACK)");
        } else {
            snprintf(buf, sizeof(buf), "SRC: %s", koleos_ota_source_label(ota->source));
        }
        set_label_text(btn_label(s_ota_src), buf);
        if (ota->active) {
            set_border_color(s_ota_src, COL_SEC);
            set_text_color(btn_label(s_ota_src), COL_SEC);
            if (!lv_obj_has_state(s_ota_src, LV_STATE_DISABLED)) {
                lv_obj_add_state(s_ota_src, LV_STATE_DISABLED);
            }
        } else {
            set_border_color(s_ota_src, s_theme.accent);
            set_text_color(btn_label(s_ota_src), s_theme.accent);
            if (lv_obj_has_state(s_ota_src, LV_STATE_DISABLED)) {
                lv_obj_clear_state(s_ota_src, LV_STATE_DISABLED);
            }
        }
    }

    if (ota->active) {
        set_border_color(s_ota_stop, COL_RED);
        set_text_color(btn_label(s_ota_stop), COL_RED);
        if (lv_obj_has_state(s_ota_stop, LV_STATE_DISABLED)) {
            lv_obj_clear_state(s_ota_stop, LV_STATE_DISABLED);
        }
    } else {
        set_border_color(s_ota_stop, COL_SEC);
        set_text_color(btn_label(s_ota_stop), COL_SEC);
        if (!lv_obj_has_state(s_ota_stop, LV_STATE_DISABLED)) {
            lv_obj_add_state(s_ota_stop, LV_STATE_DISABLED);
        }
    }

    if (s_can_log_btn && s_can_log_info) {
        koleos_can_log_status_t lg;
        koleos_can_log_status(&lg);
        if (lg.active) {
            set_label_text(btn_label(s_can_log_btn), "STOP LOG");
            set_border_color(s_can_log_btn, COL_RED);
            set_text_color(btn_label(s_can_log_btn), COL_RED);
            if (lv_obj_has_state(s_can_log_btn, LV_STATE_DISABLED)) {
                lv_obj_clear_state(s_can_log_btn, LV_STATE_DISABLED);
            }
            if (lg.filename[0] != '\0') {
                if (lg.dropped > 0u) {
                    snprintf(buf, sizeof(buf), "REC %s %lu D%lu", lg.filename,
                             (unsigned long)lg.frames, (unsigned long)lg.dropped);
                } else {
                    snprintf(buf, sizeof(buf), "REC %s %lu", lg.filename,
                             (unsigned long)lg.frames);
                }
            } else {
                snprintf(buf, sizeof(buf), "%s", lg.status[0] ? lg.status : "OPENING SD...");
            }
            set_label_text(s_can_log_info, buf);
            set_text_color(s_can_log_info, COL_RED);
        } else {
            set_label_text(btn_label(s_can_log_btn), "CAN LOG");
            if (ota->active) {
                set_border_color(s_can_log_btn, COL_SEC);
                set_text_color(btn_label(s_can_log_btn), COL_SEC);
                if (!lv_obj_has_state(s_can_log_btn, LV_STATE_DISABLED)) {
                    lv_obj_add_state(s_can_log_btn, LV_STATE_DISABLED);
                }
            } else {
                set_border_color(s_can_log_btn, COL_AMBER);
                set_text_color(btn_label(s_can_log_btn), COL_AMBER);
                if (lv_obj_has_state(s_can_log_btn, LV_STATE_DISABLED)) {
                    lv_obj_clear_state(s_can_log_btn, LV_STATE_DISABLED);
                }
            }
            if (lg.err) {
                set_label_text(s_can_log_info, lg.status[0] ? lg.status : "LOG ERR");
                set_text_color(s_can_log_info, COL_RED);
            } else if (lg.filename[0] != '\0') {
                snprintf(buf, sizeof(buf), "SAVED %s (%lu)", lg.filename,
                         (unsigned long)lg.frames);
                set_label_text(s_can_log_info, buf);
                set_text_color(s_can_log_info, COL_OK);
            } else {
                set_label_text(s_can_log_info, "TEMP SWC LOG (SD)");
                set_text_color(s_can_log_info, COL_SEC);
            }
        }
    }

    if (s_ble_pair_btn && s_ble_clear_btn) {
        koleos_ble_remote_info_t rinfo;
        koleos_ble_get_remote_info(&rinfo);
        const char *ptxt = "BLE PAIR";
        lv_color_t pcol = s_theme.accent;
        switch (rinfo.state) {
        case KOLEOS_BLE_REM_PAIRING:
            ptxt = "PAIRING...";
            pcol = COL_AMBER;
            break;
        case KOLEOS_BLE_REM_SEARCHING:
            ptxt = "REM SEARCH";
            pcol = COL_AMBER;
            break;
        case KOLEOS_BLE_REM_CONNECTING:
            ptxt = "REM LINK...";
            pcol = COL_AMBER;
            break;
        case KOLEOS_BLE_REM_READY:
            ptxt = "REM: READY";
            pcol = COL_OK;
            break;
        case KOLEOS_BLE_REM_UNPAIRED:
        default:
            ptxt = "BLE PAIR";
            pcol = s_theme.accent;
            break;
        }
        set_label_text(btn_label(s_ble_pair_btn), ptxt);
        set_border_color(s_ble_pair_btn, pcol);
        set_text_color(btn_label(s_ble_pair_btn), pcol);

        bool can_clear = rinfo.has_bond || rinfo.connected ||
                         rinfo.state == KOLEOS_BLE_REM_PAIRING ||
                         rinfo.state == KOLEOS_BLE_REM_CONNECTING;
        if (can_clear) {
            set_border_color(s_ble_clear_btn, COL_AMBER);
            set_text_color(btn_label(s_ble_clear_btn), COL_AMBER);
            if (lv_obj_has_state(s_ble_clear_btn, LV_STATE_DISABLED)) {
                lv_obj_clear_state(s_ble_clear_btn, LV_STATE_DISABLED);
            }
        } else {
            set_border_color(s_ble_clear_btn, COL_SEC);
            set_text_color(btn_label(s_ble_clear_btn), COL_SEC);
            if (!lv_obj_has_state(s_ble_clear_btn, LV_STATE_DISABLED)) {
                lv_obj_add_state(s_ble_clear_btn, LV_STATE_DISABLED);
            }
        }
    }

    {
        bool rtc_ok = (rtc_time_str != NULL && rtc_time_str[0] != '\0');
        koleos_time_sync_state_t t_st =
            koleos_ota_resolve_time_sync(rtc_ok, ota->time_syncing, ota->time_sync_src);
        if (s_ota_rtc_lbl) {
            set_label_text(s_ota_rtc_lbl, koleos_ota_time_sync_label(t_st));
            set_text_color(s_ota_rtc_lbl, koleos_ota_time_is_synced(t_st) ? COL_OK : COL_AMBER);
        }
        if (s_ota_rtc_val) {
            if (rtc_ok) {
                set_label_text(s_ota_rtc_val, rtc_time_str);
                set_text_color(s_ota_rtc_val, COL_WHITE);
            } else {
                set_label_text(s_ota_rtc_val, "----/--/-- --:--:--");
                set_text_color(s_ota_rtc_val, COL_AMBER);
            }
        }
    }
}

static void update_p4(const vehicle_telemetry_t *t)
{
    char buf[32];
    if (!t->imu_valid) {
        set_label_text(s_gm_total, "TOTAL --");
        set_label_text(s_gm_lat, "LAT --");
        set_label_text(s_gm_lon, "LON --");
        set_label_text(s_gm_peak, "PEAK --");
        if (!s_gm_ball_placed || s_gm_ball_dx != 0 || s_gm_ball_dy != 0) {
            lv_obj_align(s_gm_ball, LV_ALIGN_CENTER, 0, 0);
            s_gm_ball_dx = 0;
            s_gm_ball_dy = 0;
            s_gm_ball_placed = true;
        }
        for (int i = 0; i < 7; ++i) {
            set_obj_hidden(s_gm_trail[i], true);
            s_gm_trail_placed[i] = false;
        }
        return;
    }

    s_disp_lat = damp(s_disp_lat, t->lat_g);
    s_disp_lon = damp(s_disp_lon, t->lon_g);
    float total = koleos_imu_total_g(s_disp_lat, s_disp_lon);

    snprintf(buf, sizeof(buf), "TOTAL %.2f", t->total_g);
    set_label_text(s_gm_total, buf);
    set_text_color(s_gm_total, g_ball_color(t->total_g));
    snprintf(buf, sizeof(buf), "LAT %+.2f", t->lat_g);
    set_label_text(s_gm_lat, buf);
    snprintf(buf, sizeof(buf), "LON %+.2f", t->lon_g);
    set_label_text(s_gm_lon, buf);
    snprintf(buf, sizeof(buf), "PEAK %.2f", t->peak_total_g);
    set_label_text(s_gm_peak, buf);

    lv_coord_t dx = 0, dy = 0;
    g_to_dial(s_disp_lat, s_disp_lon, 112, &dx, &dy);
    if (!s_gm_ball_placed || s_gm_ball_dx != dx || s_gm_ball_dy != dy) {
        lv_obj_align(s_gm_ball, LV_ALIGN_CENTER, dx, dy);
        s_gm_ball_dx = dx;
        s_gm_ball_dy = dy;
        s_gm_ball_placed = true;
    }
    lv_color_t bc = g_ball_color(total);
    set_bg_color(s_gm_ball, bc);
    if (lv_obj_get_style_outline_color(s_gm_ball, 0).full != bc.full) {
        lv_obj_set_style_outline_color(s_gm_ball, bc, 0);
    }

    if (s_trail_n < 7) {
        s_trail_lat[s_trail_n] = s_disp_lat;
        s_trail_lon[s_trail_n] = s_disp_lon;
        s_trail_n++;
    } else {
        for (int i = 0; i < 6; ++i) {
            s_trail_lat[i] = s_trail_lat[i + 1];
            s_trail_lon[i] = s_trail_lon[i + 1];
        }
        s_trail_lat[6] = s_disp_lat;
        s_trail_lon[6] = s_disp_lon;
    }
    for (int i = 0; i < 7; ++i) {
        if (i >= s_trail_n) {
            set_obj_hidden(s_gm_trail[i], true);
            s_gm_trail_placed[i] = false;
            continue;
        }
        lv_coord_t tx = 0, ty = 0;
        g_to_dial(s_trail_lat[i], s_trail_lon[i], 112, &tx, &ty);
        set_obj_hidden(s_gm_trail[i], false);
        if (!s_gm_trail_placed[i] || s_gm_trail_dx[i] != tx || s_gm_trail_dy[i] != ty) {
            lv_obj_align(s_gm_trail[i], LV_ALIGN_CENTER, tx, ty);
            s_gm_trail_dx[i] = tx;
            s_gm_trail_dy[i] = ty;
            s_gm_trail_placed[i] = true;
        }
        lv_opa_t opa = (lv_opa_t)(30 + (i * 18));
        set_bg_opa(s_gm_trail[i], opa);
        set_bg_color(s_gm_trail[i], g_ball_color(koleos_imu_total_g(s_trail_lat[i], s_trail_lon[i])));
    }
}

static uint8_t compute_target_brightness(const vehicle_telemetry_t *t, int hour_local)
{
    bool night = false;
    bool night_known = false;
    if (t != NULL && t->day_night_valid) {
        night = t->is_night;
        night_known = true;
    } else if (hour_local >= 0) {
        night = (hour_local >= 20 || hour_local < 6);
        night_known = true;
    }

    if (t != NULL && t->dimmer_pct.valid && isfinite(t->dimmer_pct.value)) {
        float d = t->dimmer_pct.value;
        if (d < 0.0f) {
            d = 0.0f;
        }
        if (d > 100.0f) {
            d = 100.0f;
        }
        float target = night ? (15.0f + (d / 100.0f) * 45.0f)
                             : (45.0f + (d / 100.0f) * 55.0f);
        if (target < 15.0f) {
            target = 15.0f;
        }
        if (target > 100.0f) {
            target = 100.0f;
        }
        return (uint8_t)lroundf(target);
    }
    if (!night_known) {
        return 80u;
    }
    return night ? 35u : 90u;
}

static void apply_day_night(const vehicle_telemetry_t *t, int hour)
{
    float target = (s_dial_bri_override >= 15)
                       ? (float)s_dial_bri_override
                       : (float)compute_target_brightness(t, hour);
    if (s_disp_bri < 0.0f) {
        s_disp_bri = target;
    } else {
        s_disp_bri += (target - s_disp_bri) * 0.22f;
        if (fabsf(target - s_disp_bri) < 0.45f) {
            s_disp_bri = target;
        }
    }
    int bri_i = (int)lroundf(s_disp_bri);
    if (bri_i < 15) {
        bri_i = 15;
    }
    if (bri_i > 100) {
        bri_i = 100;
    }
    if (bri_i != s_last_bri_sent) {
        s_last_bri_sent = bri_i;
        koleos_board_set_brightness((uint8_t)bri_i);
    }
}

static void on_tl_overlay_tap(lv_event_t *e)
{
    (void)e;
    koleos_ble_dismiss_alert();
    if (s_tl_overlay) {
        set_obj_hidden(s_tl_overlay, true);
    }
    if (s_tl_pill) {
        set_obj_hidden(s_tl_pill, true);
    }
    s_tl_prev_preempt = false;
    if (s_root) {
        lv_obj_invalidate(s_root);
    }
}

static void update_tl_overlay(const koleos_tl_view_t *tl)
{
    char buf[32];
    bool preempt = (tl != NULL && tl->preempt);

    if (s_tl_overlay == NULL || s_tl_pill == NULL) {
        return;
    }

    if (preempt && tl->phase == KOLEOS_TL_PHASE_PREEMPT_RED) {
        set_obj_hidden(s_tl_pill, true);
        set_obj_hidden(s_tl_overlay, false);
        set_bg_color(s_tl_overlay, tl->flash_on ? lv_color_hex(0xDC2626) : lv_color_hex(0x3B0A0A));
        set_border_color(s_tl_overlay, tl->flash_on ? lv_color_hex(0xFF9999) : lv_color_hex(0x991B1B));
        set_label_text(s_tl_title, "RED LIGHT");
        snprintf(buf, sizeof(buf), "%u", (unsigned)tl->remaining_sec);
        set_label_text(s_tl_digit, buf);
        set_obj_hidden(s_tl_digit, false);
        set_obj_hidden(s_tl_go, true);
        set_label_text(s_tl_sub, "WAIT - GET READY");
    } else if (preempt && tl->phase == KOLEOS_TL_PHASE_PREEMPT_GREEN) {
        set_obj_hidden(s_tl_pill, true);
        set_obj_hidden(s_tl_overlay, false);
        set_bg_color(s_tl_overlay, lv_color_hex(0x0F7A43));
        set_border_color(s_tl_overlay, COL_OK);
        set_label_text(s_tl_title, "GREEN LIGHT");
        set_obj_hidden(s_tl_digit, true);
        set_obj_hidden(s_tl_go, false);
        set_label_text(s_tl_sub, "SAFE TO PROCEED");
    } else if (tl != NULL && tl->phase == KOLEOS_TL_PHASE_WAIT && !tl->suppressed) {
        set_obj_hidden(s_tl_overlay, true);
        set_obj_hidden(s_tl_pill, false);
        snprintf(buf, sizeof(buf), "RED %us", (unsigned)tl->remaining_sec);
        set_label_text(s_tl_pill_lbl, buf);
    } else {
        set_obj_hidden(s_tl_overlay, true);
        set_obj_hidden(s_tl_pill, true);
    }

    if (s_tl_prev_preempt && !preempt && s_root) {
        lv_obj_invalidate(s_root);
    }
    s_tl_prev_preempt = preempt;
}

void koleos_ui_init(void)
{
    s_root = lv_scr_act();
    style_plain(s_root);

    s_tv = lv_tileview_create(s_root);
    lv_obj_set_size(s_tv, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_tv);
    lv_obj_set_style_bg_color(s_tv, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_tv, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_tv, 0, 0);
    lv_obj_set_style_pad_all(s_tv, 0, 0);
    lv_obj_set_scrollbar_mode(s_tv, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(s_tv, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_add_flag(s_tv, LV_OBJ_FLAG_SCROLL_ONE);
    lv_obj_add_event_cb(s_tv, on_tile_changed, LV_EVENT_VALUE_CHANGED, NULL);

    s_pages[0] = lv_tileview_add_tile(s_tv, 0, 0, LV_DIR_RIGHT);
    s_pages[1] = lv_tileview_add_tile(s_tv, 1, 0, LV_DIR_HOR);
    s_pages[2] = lv_tileview_add_tile(s_tv, 2, 0, LV_DIR_HOR);
    s_pages[3] = lv_tileview_add_tile(s_tv, 3, 0, LV_DIR_HOR);
    s_pages[4] = lv_tileview_add_tile(s_tv, 4, 0, LV_DIR_HOR);
    s_pages[5] = lv_tileview_add_tile(s_tv, 5, 0, LV_DIR_HOR);
    s_pages[6] = lv_tileview_add_tile(s_tv, 6, 0, LV_DIR_HOR);
    s_pages[7] = lv_tileview_add_tile(s_tv, 7, 0, LV_DIR_LEFT);
    for (int i = 0; i < KOLEOS_PAGE_COUNT; ++i) {
        style_plain(s_pages[i]);
        lv_obj_add_flag(s_pages[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_pages[i], on_root_event, LV_EVENT_CLICKED, NULL);
        lv_obj_add_event_cb(s_pages[i], on_root_event, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(s_pages[i], on_root_event, LV_EVENT_RELEASED, NULL);
    }
    build_p1(s_pages[0]);
    build_p2(s_pages[1]);
    build_p3(s_pages[2]);
    build_p4(s_pages[3]);
    build_p6(s_pages[4]); /* P5: Ponyo / Hydro Ball */
    build_p7(s_pages[5]); /* P6: Daily Trip Stats */
    build_p5(s_pages[6]); /* P7: OTA Update */
    build_p8(s_pages[7]); /* P8: Manual Shift Advisor */
    koleos_auto_page_init(&s_auto_page);
    for (int i = 0; i < KOLEOS_PAGE_COUNT; ++i) {
        s_dots[i] = lv_obj_create(s_root);
        lv_obj_set_size(s_dots[i], 8, 8);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(s_dots[i], 0, 0);
        lv_obj_set_style_bg_color(s_dots[i], COL_SEC, 0);
        lv_obj_clear_flag(s_dots[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_dots[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_dots[i], LV_ALIGN_BOTTOM_MID,
                     (lv_coord_t)(i * 14 - (KOLEOS_PAGE_COUNT - 1) * 7), -16);
    }
    show_page(0);

    /* Non-interactive circular red edge-glow warning overlay (>122 km/h on, <120 km/h off). */
    s_overspeed_glow = lv_obj_create(s_root);
    lv_obj_set_size(s_overspeed_glow, KOLEOS_LCD_W - 22, KOLEOS_LCD_H - 22);
    lv_obj_center(s_overspeed_glow);
    lv_obj_set_style_radius(s_overspeed_glow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_overspeed_glow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_overspeed_glow, 16, 0);
    lv_obj_set_style_border_color(s_overspeed_glow, COL_RED, 0);
    lv_obj_set_style_border_opa(s_overspeed_glow, LV_OPA_40, 0);
    lv_obj_set_style_pad_all(s_overspeed_glow, 0, 0);
    lv_obj_clear_flag(s_overspeed_glow, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_overspeed_glow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_overspeed_glow, LV_OBJ_FLAG_HIDDEN);

    s_overspeed_ring = lv_obj_create(s_root);
    lv_obj_set_size(s_overspeed_ring, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_overspeed_ring);
    lv_obj_set_style_radius(s_overspeed_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_overspeed_ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_overspeed_ring, 12, 0);
    lv_obj_set_style_border_color(s_overspeed_ring, COL_RED, 0);
    lv_obj_set_style_border_opa(s_overspeed_ring, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_overspeed_ring, 0, 0);
    lv_obj_clear_flag(s_overspeed_ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_overspeed_ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_overspeed_ring, LV_OBJ_FLAG_HIDDEN);

    s_summary_bg = lv_obj_create(s_root);
    lv_obj_set_size(s_summary_bg, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_summary_bg);
    lv_obj_set_style_bg_color(s_summary_bg, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_summary_bg, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_summary_bg, 0, 0);
    lv_obj_clear_flag(s_summary_bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_summary_bg, LV_OBJ_FLAG_HIDDEN);

    s_summary = lv_obj_create(s_summary_bg);
    lv_obj_set_size(s_summary, 280, 180);
    lv_obj_center(s_summary);
    lv_obj_set_style_bg_color(s_summary, COL_BG, 0);
    lv_obj_set_style_border_width(s_summary, 0, 0);
    lv_obj_clear_flag(s_summary, LV_OBJ_FLAG_SCROLLABLE);
    s_sum_title = make_label(s_summary, &lv_font_montserrat_16, COL_WHITE);
    lv_label_set_text(s_sum_title, "SHUTDOWN SUMMARY");
    lv_obj_align(s_sum_title, LV_ALIGN_TOP_MID, 0, 16);
    s_sum_cool = make_label(s_summary, &lv_font_montserrat_16, COL_INFO);
    lv_obj_align(s_sum_cool, LV_ALIGN_TOP_MID, 0, 58);
    s_sum_cvt = make_label(s_summary, &lv_font_montserrat_16, COL_INFO);
    lv_obj_align(s_sum_cvt, LV_ALIGN_TOP_MID, 0, 90);
    s_sum_volt = make_label(s_summary, &lv_font_montserrat_16, COL_INFO);
    lv_obj_align(s_sum_volt, LV_ALIGN_TOP_MID, 0, 122);

    s_fade = lv_obj_create(s_root);
    lv_obj_set_size(s_fade, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_fade);
    lv_obj_set_style_bg_color(s_fade, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_fade, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_fade, 0, 0);
    lv_obj_set_style_pad_all(s_fade, 0, 0);
    lv_obj_clear_flag(s_fade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_fade, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_fade, LV_OBJ_FLAG_HIDDEN);

    s_fade_logo = lv_obj_create(s_fade);
    lv_obj_set_size(s_fade_logo, 148, 160);
    lv_obj_align(s_fade_logo, LV_ALIGN_CENTER, 0, -24);
    style_plain(s_fade_logo);
    lv_obj_set_style_bg_opa(s_fade_logo, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_fade_logo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_fade_logo, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_fade_logo, on_fade_logo_draw, LV_EVENT_DRAW_MAIN, NULL);

    s_fade_title = make_label(s_fade, &lv_font_montserrat_28, COL_WHITE);
    lv_label_set_text(s_fade_title, "KOLEOS II");
    lv_obj_set_style_opa(s_fade_title, LV_OPA_TRANSP, 0);
    lv_obj_align(s_fade_title, LV_ALIGN_CENTER, 0, 88);

    s_fade_sub = make_label(s_fade, &lv_font_montserrat_14, COL_INFO);
    lv_label_set_text(s_fade_sub, "GOODBYE");
    lv_obj_set_style_opa(s_fade_sub, LV_OPA_TRANSP, 0);
    lv_obj_align(s_fade_sub, LV_ALIGN_CENTER, 0, 118);

    build_boot_overlay(s_root);

    /* Highest-Z-order BLE traffic-light preemption overlay and wait pill */
    s_tl_pill = lv_obj_create(s_root);
    lv_obj_set_size(s_tl_pill, 118, 30);
    lv_obj_align(s_tl_pill, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_radius(s_tl_pill, 15, 0);
    lv_obj_set_style_bg_color(s_tl_pill, lv_color_hex(0x3B0A0A), 0);
    lv_obj_set_style_bg_opa(s_tl_pill, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_tl_pill, 2, 0);
    lv_obj_set_style_border_color(s_tl_pill, lv_color_hex(0xFF3B30), 0);
    lv_obj_set_style_pad_all(s_tl_pill, 0, 0);
    lv_obj_clear_flag(s_tl_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_tl_pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_tl_pill, LV_OBJ_FLAG_HIDDEN);
    s_tl_pill_lbl = make_label(s_tl_pill, &lv_font_montserrat_14, COL_WHITE);
    lv_obj_center(s_tl_pill_lbl);

    /* Surface Dial transient mode pill (hidden unless selecting or adjusting brightness) */
    s_dial_pill = lv_obj_create(s_root);
    lv_obj_set_size(s_dial_pill, 148, 28);
    lv_obj_align(s_dial_pill, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_radius(s_dial_pill, 14, 0);
    lv_obj_set_style_bg_color(s_dial_pill, lv_color_hex(0x0B1220), 0);
    lv_obj_set_style_bg_opa(s_dial_pill, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_dial_pill, 2, 0);
    lv_obj_set_style_border_color(s_dial_pill, s_theme.accent, 0);
    lv_obj_set_style_pad_all(s_dial_pill, 0, 0);
    lv_obj_clear_flag(s_dial_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_dial_pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_dial_pill, LV_OBJ_FLAG_HIDDEN);
    s_dial_pill_lbl = make_label(s_dial_pill, &lv_font_montserrat_12, COL_WHITE);
    lv_obj_center(s_dial_pill_lbl);

    s_tl_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_tl_overlay, KOLEOS_LCD_W, KOLEOS_LCD_H);
    lv_obj_center(s_tl_overlay);
    lv_obj_set_style_radius(s_tl_overlay, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_tl_overlay, lv_color_hex(0xDC2626), 0);
    lv_obj_set_style_bg_opa(s_tl_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_tl_overlay, 12, 0);
    lv_obj_set_style_border_color(s_tl_overlay, lv_color_hex(0xFF6B6B), 0);
    lv_obj_set_style_pad_all(s_tl_overlay, 0, 0);
    lv_obj_clear_flag(s_tl_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_tl_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_tl_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_tl_overlay, on_tl_overlay_tap, LV_EVENT_CLICKED, NULL);

    s_tl_title = make_label(s_tl_overlay, &lv_font_montserrat_22, COL_WHITE);
    lv_obj_align(s_tl_title, LV_ALIGN_TOP_MID, 0, 82);
    lv_obj_set_style_text_letter_space(s_tl_title, 3, 0);

    /* koleos_font_speed_128 only contains digits 0-9 and '-' */
    s_tl_digit = make_label(s_tl_overlay, &koleos_font_speed_128, COL_WHITE);
    lv_obj_align(s_tl_digit, LV_ALIGN_CENTER, 0, 4);

    s_tl_go = make_label(s_tl_overlay, &lv_font_montserrat_48, COL_WHITE);
    lv_label_set_text(s_tl_go, "GO");
    lv_obj_align(s_tl_go, LV_ALIGN_CENTER, 0, 4);
    lv_obj_add_flag(s_tl_go, LV_OBJ_FLAG_HIDDEN);

    s_tl_sub = make_label(s_tl_overlay, &lv_font_montserrat_16, COL_WHITE);
    lv_obj_align(s_tl_sub, LV_ALIGN_BOTTOM_MID, 0, -84);
    lv_obj_set_style_text_letter_space(s_tl_sub, 2, 0);

    apply_theme(NULL);
    apply_day_night(NULL, koleos_board_hour_local());
}

static void update_p2(const vehicle_telemetry_t *t)
{
    int offline_n = 0;
    int warn_n = 0;
    for (int i = 0; i < 4; ++i) {
        char buf[24];
        const koleos_tire_t *tire = &t->tire[i];
        bool offline = !tire->online || !tire->pressure_valid ||
                       tire->pressure_raw == KOLEOS_TPMS_OFFLINE_RAW;
        if (offline) {
            static const char *wheel_name[4] = {"FL", "FR", "RR", "RL"};
            offline_n++;
            set_label_text(s_tire_name[i], wheel_name[i]);
            set_text_color(s_tire_name[i], COL_SEC);
            set_label_text(s_tire_press[i], "--");
            set_text_color(s_tire_press[i], COL_RED);
            set_label_text(s_tire_temp[i], "OFFLINE");
            set_text_color(s_tire_temp[i], COL_RED);
            continue;
        }

        set_text_color(s_tire_name[i], COL_SEC);
        snprintf(buf, sizeof(buf), "%.2f", tire->pressure_bar);
        set_label_text(s_tire_press[i], buf);
        if (tire->temp_valid && isfinite(tire->temp_c)) {
            snprintf(buf, sizeof(buf), "bar  %ld°C", (long)lroundf(tire->temp_c));
        } else {
            snprintf(buf, sizeof(buf), "bar  --°C");
        }
        set_label_text(s_tire_temp[i], buf);

        bool warn = tire->pressure_bar < TPMS_LOW_BAR || tire->pressure_bar > TPMS_HIGH_BAR ||
                    (tire->temp_valid && tire->temp_c >= TPMS_HOT_C);
        if (warn) {
            warn_n++;
        }
        set_text_color(s_tire_press[i], warn ? COL_AMBER : COL_OK);
        set_text_color(s_tire_temp[i], warn ? COL_AMBER : COL_SEC);
    }

    if (offline_n > 0) {
        set_label_text(s_tpms_status, "SENSOR OFFLINE");
        set_text_color(s_tpms_status, COL_RED);
    } else if (warn_n > 0) {
        set_label_text(s_tpms_status, "CHECK PRESSURE");
        set_text_color(s_tpms_status, COL_AMBER);
    } else {
        set_label_text(s_tpms_status, "TPMS OK");
        set_text_color(s_tpms_status, COL_OK);
    }
}

static void update_crosshair(float pitch, float roll)
{
    if (!isfinite(pitch)) {
        pitch = 0.0f;
    }
    if (!isfinite(roll)) {
        roll = 0.0f;
    }
    lv_area_t a;
    lv_obj_get_coords(s_att_meter, &a);
    lv_coord_t cx = (lv_coord_t)((a.x1 + a.x2) / 2);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);
    lv_coord_t dx = (lv_coord_t)(roll * 1.6f);
    lv_coord_t dy = (lv_coord_t)(pitch * 1.6f);
    if (dx > 28) {
        dx = 28;
    }
    if (dx < -28) {
        dx = -28;
    }
    if (dy > 28) {
        dy = 28;
    }
    if (dy < -28) {
        dy = -28;
    }
    if (s_cross_pitch == pitch && s_cross_roll == roll &&
        s_cross_h_pts[0].x == (lv_coord_t)(cx - 52 + dx) &&
        s_cross_h_pts[0].y == (lv_coord_t)(cy + dy)) {
        return;
    }
    s_cross_pitch = pitch;
    s_cross_roll = roll;
    s_cross_h_pts[0].x = cx - 52 + dx;
    s_cross_h_pts[0].y = cy + dy;
    s_cross_h_pts[1].x = cx + 52 + dx;
    s_cross_h_pts[1].y = cy + dy;
    s_cross_v_pts[0].x = cx + dx;
    s_cross_v_pts[0].y = cy - 52 + dy;
    s_cross_v_pts[1].x = cx + dx;
    s_cross_v_pts[1].y = cy + 52 + dy;
    lv_line_set_points(s_cross_h, s_cross_h_pts, 2);
    lv_line_set_points(s_cross_v, s_cross_v_pts, 2);
}

static void on_st_bar_click(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < (int)KOLEOS_STATS_DAYS) {
        s_st_sel_idx = idx;
    }
}

static void on_st_mode_click(lv_event_t *e)
{
    (void)e;
    s_st_metric_time = !s_st_metric_time;
    if (s_st_mode_btn) {
        set_label_text(btn_label(s_st_mode_btn),
                       s_st_metric_time ? "VIEW: TIME" : "VIEW: KM");
    }
}

static void on_st_reset_click(lv_event_t *e)
{
    (void)e;
    uint32_t now = lv_tick_get();
    if (!s_st_reset_armed || (now - s_st_reset_arm_ms) > 3000u) {
        s_st_reset_armed = true;
        s_st_reset_arm_ms = now;
        if (s_st_reset_btn) {
            set_border_color(s_st_reset_btn, COL_RED);
            set_text_color(btn_label(s_st_reset_btn), COL_RED);
            set_label_text(btn_label(s_st_reset_btn), "CONFIRM?");
        }
        return;
    }
    s_st_reset_armed = false;
    atomic_store(&s_st_reset_req, true);
    s_st_sel_idx = -1;
    if (s_st_reset_btn) {
        set_border_color(s_st_reset_btn, COL_SEC);
        set_text_color(btn_label(s_st_reset_btn), COL_SEC);
        set_label_text(btn_label(s_st_reset_btn), "RESET DAY");
    }
}

bool koleos_ui_boot_done(void)
{
    return atomic_load(&s_boot_done);
}

bool koleos_ui_take_stats_reset(void)
{
    return atomic_exchange(&s_st_reset_req, false);
}

static void build_p7(lv_obj_t *page)
{
    lv_obj_t *title = make_label(page, &lv_font_montserrat_16, COL_WHITE);
    lv_label_set_text(title, "TRIP STATS");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    s_st_date = make_label(page, &lv_font_montserrat_14, s_theme.accent);
    lv_label_set_text(s_st_date, "TODAY");
    lv_obj_align(s_st_date, LV_ALIGN_TOP_MID, 0, 52);

    /* Hero dual KPI row: Distance (left) | Drive Time (right) */
    lv_obj_t *dist_cap = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(dist_cap, "DISTANCE");
    lv_obj_set_pos(dist_cap, 92, 84);

    s_st_dist = make_label(page, &lv_font_montserrat_28, COL_WHITE);
    lv_label_set_text(s_st_dist, "0.0 km");
    lv_obj_set_pos(s_st_dist, 92, 102);

    lv_obj_t *sep = lv_obj_create(page);
    lv_obj_set_size(sep, 1, 52);
    lv_obj_set_style_bg_color(sep, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(sep, 0, 0);
    lv_obj_clear_flag(sep, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(sep, 233, 86);

    lv_obj_t *time_cap = make_label(page, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(time_cap, "DRIVE TIME");
    lv_obj_set_pos(time_cap, 250, 84);

    s_st_time = make_label(page, &lv_font_montserrat_28, s_theme.accent);
    lv_label_set_text(s_st_time, "0m");
    lv_obj_set_pos(s_st_time, 250, 102);

    /* 3-column secondary strip: AVG | MAX | 7D */
    s_st_avg = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_st_avg, "AVG --");
    lv_obj_set_pos(s_st_avg, 78, 154);

    s_st_max = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_st_max, "MAX --");
    lv_obj_set_pos(s_st_max, 184, 154);

    s_st_week = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_st_week, "7D 0 km");
    lv_obj_set_pos(s_st_week, 286, 154);

    /* Mainstream 7-day vertical histogram bars */
    lv_coord_t chart_x0 = 94;
    lv_coord_t chart_y0 = 188;
    lv_coord_t bar_w = 26;
    lv_coord_t bar_h = 116;
    lv_coord_t gap = 16;

    for (int i = 0; i < (int)KOLEOS_STATS_DAYS; ++i) {
        lv_coord_t bx = (lv_coord_t)(chart_x0 + i * (bar_w + gap));
        lv_obj_t *track = lv_obj_create(page);
        lv_obj_set_size(track, bar_w, bar_h);
        lv_obj_set_pos(track, bx, chart_y0);
        lv_obj_set_style_bg_color(track, lv_color_hex(0x131B29), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(track, 6, 0);
        lv_obj_set_style_border_width(track, 0, 0);
        lv_obj_set_style_pad_all(track, 0, 0);
        lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(track, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(track, on_st_bar_click, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_st_bar_btn[i] = track;

        lv_obj_t *fill = lv_obj_create(track);
        lv_obj_set_size(fill, bar_w, 6);
        lv_obj_align(fill, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(fill, s_theme.accent, 0);
        lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(fill, 6, 0);
        lv_obj_set_style_border_width(fill, 0, 0);
        lv_obj_clear_flag(fill, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(fill, LV_OBJ_FLAG_SCROLLABLE);
        s_st_bar_fill[i] = fill;

        lv_obj_t *lbl = make_label(page, &lv_font_montserrat_12, COL_SEC);
        lv_label_set_text(lbl, "--");
        lv_obj_set_width(lbl, 36);
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(lbl, (lv_coord_t)(bx - 5), (lv_coord_t)(chart_y0 + bar_h + 6));
        s_st_bar_lbl[i] = lbl;
    }

    /* Bottom mode & reset actions */
    s_st_mode_btn = lv_obj_create(page);
    lv_obj_set_size(s_st_mode_btn, 118, 34);
    lv_obj_set_pos(s_st_mode_btn, 108, 358);
    lv_obj_set_style_bg_color(s_st_mode_btn, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(s_st_mode_btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_st_mode_btn, 10, 0);
    lv_obj_set_style_border_width(s_st_mode_btn, 1, 0);
    lv_obj_set_style_border_color(s_st_mode_btn, s_theme.accent, 0);
    lv_obj_clear_flag(s_st_mode_btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_st_mode_btn, on_st_mode_click, LV_EVENT_CLICKED, NULL);
    lv_obj_t *mlbl = make_label(s_st_mode_btn, &lv_font_montserrat_12, s_theme.accent);
    lv_label_set_text(mlbl, "VIEW: KM");
    lv_obj_center(mlbl);

    s_st_reset_btn = lv_obj_create(page);
    lv_obj_set_size(s_st_reset_btn, 118, 34);
    lv_obj_set_pos(s_st_reset_btn, 240, 358);
    lv_obj_set_style_bg_color(s_st_reset_btn, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(s_st_reset_btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_st_reset_btn, 10, 0);
    lv_obj_set_style_border_width(s_st_reset_btn, 1, 0);
    lv_obj_set_style_border_color(s_st_reset_btn, COL_SEC, 0);
    lv_obj_clear_flag(s_st_reset_btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_st_reset_btn, on_st_reset_click, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rlbl = make_label(s_st_reset_btn, &lv_font_montserrat_12, COL_SEC);
    lv_label_set_text(rlbl, "RESET DAY");
    lv_obj_center(rlbl);
}

static void format_dur_short(uint32_t sec, char *out, size_t cap)
{
    uint32_t h = sec / 3600u;
    uint32_t m = (sec % 3600u) / 60u;
    if (h > 0u) {
        snprintf(out, cap, "%luh %02lum", (unsigned long)h, (unsigned long)m);
    } else {
        snprintf(out, cap, "%lum", (unsigned long)m);
    }
}

static void update_p7(const koleos_stats_t *st)
{
    if (st == NULL || st->count == 0u) {
        return;
    }

    if (s_st_reset_armed && (lv_tick_get() - s_st_reset_arm_ms) > 3000u) {
        s_st_reset_armed = false;
        if (s_st_reset_btn) {
            set_border_color(s_st_reset_btn, COL_SEC);
            set_text_color(btn_label(s_st_reset_btn), COL_SEC);
            set_label_text(btn_label(s_st_reset_btn), "RESET DAY");
        }
    }

    int latest = (int)st->count - 1;
    int active = (s_st_sel_idx >= 0 && s_st_sel_idx <= latest) ? s_st_sel_idx : latest;
    const koleos_day_stat_t *d = &st->days[active];

    char buf[48];
    if (active == latest) {
        if (d->ymd != 0u) {
            unsigned mo = (unsigned)((d->ymd / 100u) % 100u);
            unsigned dy = (unsigned)(d->ymd % 100u);
            snprintf(buf, sizeof(buf), "TODAY  %02u/%02u  (%u TRIPS)", mo, dy, (unsigned)d->trips);
        } else {
            snprintf(buf, sizeof(buf), "TODAY  (%u TRIPS)", (unsigned)d->trips);
        }
    } else if (d->ymd != 0u) {
        unsigned yr = (unsigned)(d->ymd / 10000u);
        unsigned mo = (unsigned)((d->ymd / 100u) % 100u);
        unsigned dy = (unsigned)(d->ymd % 100u);
        snprintf(buf, sizeof(buf), "%04u-%02u-%02u  (%u TRIPS)", yr, mo, dy, (unsigned)d->trips);
    } else {
        snprintf(buf, sizeof(buf), "DAY %d  (%u TRIPS)", active + 1, (unsigned)d->trips);
    }
    set_label_text(s_st_date, buf);
    set_text_color(s_st_date, s_theme.accent);

    float dist_km = (float)d->distance_m / 1000.0f;
    snprintf(buf, sizeof(buf), "%.1f km", dist_km);
    set_label_text(s_st_dist, buf);

    format_dur_short(d->drive_sec, buf, sizeof(buf));
    set_label_text(s_st_time, buf);
    set_text_color(s_st_time, s_theme.accent);

    float avg = koleos_stats_avg_kmh(d);
    if (avg > 0.1f) {
        snprintf(buf, sizeof(buf), "AVG %u", (unsigned)lroundf(avg));
    } else {
        snprintf(buf, sizeof(buf), "AVG --");
    }
    set_label_text(s_st_avg, buf);

    if (d->max_speed_x10 > 0u) {
        snprintf(buf, sizeof(buf), "MAX %u", (unsigned)((d->max_speed_x10 + 5u) / 10u));
    } else {
        snprintf(buf, sizeof(buf), "MAX --");
    }
    set_label_text(s_st_max, buf);

    uint32_t wk_dist = 0u, wk_sec = 0u;
    koleos_stats_week_totals(st, &wk_dist, &wk_sec, NULL);
    (void)wk_sec;
    snprintf(buf, sizeof(buf), "7D %lu km", (unsigned long)((wk_dist + 500u) / 1000u));
    set_label_text(s_st_week, buf);

    uint32_t max_val = 1u;
    for (int i = 0; i < (int)st->count && i < (int)KOLEOS_STATS_DAYS; ++i) {
        uint32_t v = s_st_metric_time ? st->days[i].drive_sec : st->days[i].distance_m;
        if (v > max_val) {
            max_val = v;
        }
    }

    int offset = (int)KOLEOS_STATS_DAYS - (int)st->count;
    for (int slot = 0; slot < (int)KOLEOS_STATS_DAYS; ++slot) {
        int di = slot - offset;
        if (di < 0 || di >= (int)st->count) {
            lv_obj_set_height(s_st_bar_fill[slot], 4);
            lv_obj_align(s_st_bar_fill[slot], LV_ALIGN_BOTTOM_MID, 0, 0);
            set_bg_color(s_st_bar_fill[slot], lv_color_hex(0x1E293B));
            set_label_text(s_st_bar_lbl[slot], "--");
            set_text_color(s_st_bar_lbl[slot], COL_SEC);
            continue;
        }
        const koleos_day_stat_t *ds = &st->days[di];
        uint32_t val = s_st_metric_time ? ds->drive_sec : ds->distance_m;
        lv_coord_t h = (val == 0u) ? 4 : (lv_coord_t)(10 + ((uint64_t)val * 102u) / max_val);
        if (h > 112) {
            h = 112;
        }
        bool is_sel = (di == active);
        lv_obj_set_height(s_st_bar_fill[slot], h);
        lv_obj_align(s_st_bar_fill[slot], LV_ALIGN_BOTTOM_MID, 0, 0);
        set_bg_color(s_st_bar_fill[slot], is_sel ? s_theme.accent : lv_color_hex(0x475569));

        if (di == latest) {
            snprintf(buf, sizeof(buf), "NOW");
        } else if (ds->ymd != 0u) {
            snprintf(buf, sizeof(buf), "%02u", (unsigned)(ds->ymd % 100u));
        } else {
            snprintf(buf, sizeof(buf), "D%d", di + 1);
        }
        set_label_text(s_st_bar_lbl[slot], buf);
        set_text_color(s_st_bar_lbl[slot], is_sel ? s_theme.accent : COL_SEC);
    }

    if (s_st_mode_btn) {
        set_border_color(s_st_mode_btn, s_theme.accent);
        set_text_color(btn_label(s_st_mode_btn), s_theme.accent);
    }
}

static void on_draw_p8_banner(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    if (!obj || !draw_ctx) {
        return;
    }
    if (s_p8_shift_hint != KOLEOS_SHIFT_UP &&
        s_p8_shift_hint != KOLEOS_SHIFT_UP_URGENT &&
        s_p8_shift_hint != KOLEOS_SHIFT_DOWN) {
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_coord_t cy = (lv_coord_t)((a.y1 + a.y2) / 2);
    lv_coord_t lx = (lv_coord_t)(a.x1 + 24);
    lv_coord_t rx = (lv_coord_t)(a.x2 - 24);

    lv_color_t col = COL_INFO;
    if (s_p8_shift_hint == KOLEOS_SHIFT_UP_URGENT) {
        col = ((lv_tick_get() % 300u) < 150u) ? COL_WHITE : COL_RED;
    } else if (s_p8_shift_hint == KOLEOS_SHIFT_UP) {
        col = COL_AMBER;
    }

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = col;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;

    lv_coord_t xs[2] = {lx, rx};
    for (int i = 0; i < 2; ++i) {
        lv_coord_t cx = xs[i];
        lv_point_t tri[3];
        if (s_p8_shift_hint == KOLEOS_SHIFT_DOWN) {
            tri[0].x = cx;
            tri[0].y = (lv_coord_t)(cy + 9);
            tri[1].x = (lv_coord_t)(cx - 9);
            tri[1].y = (lv_coord_t)(cy - 7);
            tri[2].x = (lv_coord_t)(cx + 9);
            tri[2].y = (lv_coord_t)(cy - 7);
        } else {
            tri[0].x = cx;
            tri[0].y = (lv_coord_t)(cy - 9);
            tri[1].x = (lv_coord_t)(cx - 9);
            tri[1].y = (lv_coord_t)(cy + 7);
            tri[2].x = (lv_coord_t)(cx + 9);
            tri[2].y = (lv_coord_t)(cy + 7);
        }
        lv_draw_polygon(draw_ctx, &dsc, tri, 3);
    }
}

static void build_p8(lv_obj_t *page)
{
    s_p8_rpm_arc = make_arc(page, 438, 135, 45, COL_RPM_BG, COL_INFO, 16);
    lv_arc_set_range(s_p8_rpm_arc, 0, 6500);

    s_p8_title = make_label(page, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_p8_title, "MANUAL SHIFT");
    lv_obj_align(s_p8_title, LV_ALIGN_TOP_MID, 0, 44);

    s_p8_banner = lv_obj_create(page);
    lv_obj_set_size(s_p8_banner, 232, 54);
    lv_obj_align(s_p8_banner, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_style_bg_color(s_p8_banner, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(s_p8_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_p8_banner, COL_TRACK, 0);
    lv_obj_set_style_border_width(s_p8_banner, 2, 0);
    lv_obj_set_style_radius(s_p8_banner, 16, 0);
    lv_obj_set_style_pad_all(s_p8_banner, 0, 0);
    lv_obj_clear_flag(s_p8_banner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_p8_banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_p8_banner, on_draw_p8_banner, LV_EVENT_DRAW_MAIN, NULL);
    s_p8_banner_lbl = make_label(s_p8_banner, &lv_font_montserrat_18, COL_SEC);
    lv_label_set_text(s_p8_banner_lbl, "SHIFT TO M");
    lv_obj_center(s_p8_banner_lbl);

    s_p8_gear_box = lv_obj_create(page);
    lv_obj_set_size(s_p8_gear_box, 134, 84);
    lv_obj_align(s_p8_gear_box, LV_ALIGN_TOP_MID, 0, 144);
    lv_obj_set_style_bg_color(s_p8_gear_box, COL_CARD, 0);
    lv_obj_set_style_border_color(s_p8_gear_box, COL_INFO, 0);
    lv_obj_set_style_border_width(s_p8_gear_box, 3, 0);
    lv_obj_set_style_radius(s_p8_gear_box, 18, 0);
    lv_obj_set_style_pad_all(s_p8_gear_box, 0, 0);
    lv_obj_clear_flag(s_p8_gear_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_p8_gear_box, LV_OBJ_FLAG_SCROLLABLE);
    s_p8_gear = make_label(s_p8_gear_box, &lv_font_montserrat_48, COL_WHITE);
    lv_label_set_text(s_p8_gear, "-");
    lv_obj_center(s_p8_gear);

    /* Dual Speed & Torque columns */
    s_p8_spd_val = make_label(page, &lv_font_montserrat_32, COL_WHITE);
    lv_label_set_text(s_p8_spd_val, "--");
    lv_obj_set_width(s_p8_spd_val, 128);
    lv_obj_set_style_text_align(s_p8_spd_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_p8_spd_val, LV_ALIGN_TOP_MID, -84, 248);
    lv_obj_t *spd_cap = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(spd_cap, "SPEED km/h");
    lv_obj_align(spd_cap, LV_ALIGN_TOP_MID, -84, 286);

    lv_obj_t *div = lv_obj_create(page);
    lv_obj_set_size(div, 2, 48);
    lv_obj_align(div, LV_ALIGN_TOP_MID, 0, 252);
    lv_obj_set_style_bg_color(div, COL_TRACK, 0);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(div, 0, 0);
    lv_obj_clear_flag(div, LV_OBJ_FLAG_CLICKABLE);

    s_p8_trq_val = make_label(page, &lv_font_montserrat_32, COL_INFO);
    lv_label_set_text(s_p8_trq_val, "--");
    lv_obj_set_width(s_p8_trq_val, 128);
    lv_obj_set_style_text_align(s_p8_trq_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_p8_trq_val, LV_ALIGN_TOP_MID, 84, 248);
    lv_obj_t *trq_cap = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(trq_cap, "TORQUE Nm");
    lv_obj_align(trq_cap, LV_ALIGN_TOP_MID, 84, 286);

    s_p8_rpm_val = make_label(page, &lv_font_montserrat_24, COL_INFO);
    lv_label_set_text(s_p8_rpm_val, "-- RPM");
    lv_obj_align(s_p8_rpm_val, LV_ALIGN_TOP_MID, 0, 326);

    s_p8_band_lbl = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_p8_band_lbl, "AUTO SHIFT ADVISOR");
    lv_obj_align(s_p8_band_lbl, LV_ALIGN_TOP_MID, 0, 358);

    s_p8_ref_lbl = make_label(page, &lv_font_montserrat_14, COL_SEC);
    lv_label_set_text(s_p8_ref_lbl, "M5R 2.0L | JF016E");
    lv_obj_align(s_p8_ref_lbl, LV_ALIGN_TOP_MID, 0, 380);
}

static void update_p8(const vehicle_telemetry_t *t, const koleos_shift_advice_t *adv, int rpm_i)
{
    char buf[48];
    if (t == NULL || adv == NULL) {
        return;
    }

    lv_arc_set_value(s_p8_rpm_arc, rpm_i);
    set_label_text(s_p8_gear, t->gear_valid ? koleos_gear_label(t->gear) : "-");

    if (t->speed_kmh.valid && isfinite(t->speed_kmh.value)) {
        snprintf(buf, sizeof(buf), "%d", (int)(s_disp_speed + 0.5f));
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    set_label_text(s_p8_spd_val, buf);

    if (t->torque_nm.valid && isfinite(t->torque_nm.value)) {
        snprintf(buf, sizeof(buf), "%ld", (long)lroundf(t->torque_nm.value));
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    set_label_text(s_p8_trq_val, buf);

    if (t->rpm.valid && isfinite(t->rpm.value)) {
        snprintf(buf, sizeof(buf), "%ld RPM", (long)lroundf(t->rpm.value));
    } else {
        snprintf(buf, sizeof(buf), "-- RPM");
    }
    set_label_text(s_p8_rpm_val, buf);

    lv_color_t hint_col = s_theme.accent;
    lv_color_t banner_bg = lv_color_hex(0x0D1117);
    lv_color_t banner_bd = COL_TRACK;
    lv_color_t banner_fg = COL_SEC;

    switch (adv->hint) {
    case KOLEOS_SHIFT_UP_URGENT: {
        bool flash = ((lv_tick_get() % 300u) < 150u);
        hint_col = COL_RED;
        banner_bg = flash ? COL_RED : lv_color_hex(0x3B0A0A);
        banner_bd = COL_RED;
        banner_fg = flash ? COL_WHITE : COL_RED;
        if (adv->target_gear_num > 0u) {
            snprintf(buf, sizeof(buf), "SHIFT +  M%u", (unsigned)adv->target_gear_num);
        } else {
            snprintf(buf, sizeof(buf), "UPSHIFT +");
        }
        break;
    }
    case KOLEOS_SHIFT_UP:
        hint_col = COL_AMBER;
        banner_bg = lv_color_hex(0x2B1B05);
        banner_bd = COL_AMBER;
        banner_fg = COL_AMBER;
        if (adv->target_gear_num > 0u) {
            snprintf(buf, sizeof(buf), "SHIFT +  M%u", (unsigned)adv->target_gear_num);
        } else {
            snprintf(buf, sizeof(buf), "UPSHIFT +");
        }
        break;
    case KOLEOS_SHIFT_DOWN:
        hint_col = COL_INFO;
        banner_bg = lv_color_hex(0x082233);
        banner_bd = COL_INFO;
        banner_fg = COL_INFO;
        if (adv->target_gear_num > 0u) {
            snprintf(buf, sizeof(buf), "SHIFT -  M%u", (unsigned)adv->target_gear_num);
        } else {
            snprintf(buf, sizeof(buf), "DOWNSHIFT -");
        }
        break;
    case KOLEOS_SHIFT_HOLD:
        hint_col = COL_OK;
        banner_bg = lv_color_hex(0x072617);
        banner_bd = COL_OK;
        banner_fg = COL_OK;
        snprintf(buf, sizeof(buf), "OPTIMAL BAND");
        break;
    case KOLEOS_SHIFT_NONE:
    default:
        hint_col = s_theme.accent;
        banner_bg = lv_color_hex(0x0D1117);
        banner_bd = COL_TRACK;
        banner_fg = COL_SEC;
        snprintf(buf, sizeof(buf), "SHIFT TO M");
        break;
    }

    set_arc_color(s_p8_rpm_arc, hint_col);
    set_border_color(s_p8_gear_box, hint_col);
    set_text_color(s_p8_rpm_val, hint_col);
    set_bg_color(s_p8_banner, banner_bg);
    set_border_color(s_p8_banner, banner_bd);
    set_text_color(s_p8_banner_lbl, banner_fg);
    set_label_text(s_p8_banner_lbl, buf);
    lv_obj_invalidate(s_p8_banner);

    if (adv->hint != KOLEOS_SHIFT_NONE) {
        const char *mode_tag = "ECO";
        lv_color_t band_col = COL_SEC;
        switch (adv->mode) {
        case KOLEOS_SHIFT_MODE_CVT_PROT:
            mode_tag = "CVT HOT";
            band_col = COL_RED;
            break;
        case KOLEOS_SHIFT_MODE_ENG_BRAKE:
            mode_tag = "ENG BRK";
            band_col = COL_INFO;
            break;
        case KOLEOS_SHIFT_MODE_POWER:
            mode_tag = "PWR";
            band_col = COL_AMBER;
            break;
        case KOLEOS_SHIFT_MODE_NORM:
            mode_tag = "NORM";
            band_col = COL_SEC;
            break;
        case KOLEOS_SHIFT_MODE_ECO:
        default:
            mode_tag = "ECO";
            band_col = COL_SEC;
            break;
        }
        set_text_color(s_p8_band_lbl, band_col);

        if (adv->mode == KOLEOS_SHIFT_MODE_CVT_PROT) {
            snprintf(buf, sizeof(buf), "%s | UP %u", mode_tag, (unsigned)lroundf(adv->up_rpm));
        } else if (adv->mode == KOLEOS_SHIFT_MODE_ENG_BRAKE) {
            snprintf(buf, sizeof(buf), "%s | HOLD <= %u", mode_tag, (unsigned)lroundf(adv->up_rpm));
        } else if (adv->current_gear_num >= 7u) {
            snprintf(buf, sizeof(buf), "%s | TOP  DN %u", mode_tag, (unsigned)lroundf(adv->down_rpm));
        } else if (adv->current_gear_num == 1u) {
            snprintf(buf, sizeof(buf), "%s | UP %u  1ST", mode_tag, (unsigned)lroundf(adv->up_rpm));
        } else if (adv->current_gear_num >= 2u) {
            snprintf(buf, sizeof(buf), "%s | UP %u  DN %u",
                     mode_tag,
                     (unsigned)lroundf(adv->up_rpm), (unsigned)lroundf(adv->down_rpm));
        } else {
            snprintf(buf, sizeof(buf), "%s | UP %u RPM", mode_tag, (unsigned)lroundf(adv->up_rpm));
        }
        set_label_text(s_p8_band_lbl, buf);

        if (adv->current_gear_num >= 7u) {
            snprintf(buf, sizeof(buf), "REF %u+ km/h%s",
                     (unsigned)adv->ref_spd_min_kmh,
                     adv->tcc_locked_est ? "  TCC" : "");
        } else if (adv->current_gear_num >= 1u) {
            snprintf(buf, sizeof(buf), "REF %u-%u km/h%s",
                     (unsigned)adv->ref_spd_min_kmh,
                     (unsigned)adv->ref_spd_max_kmh,
                     adv->tcc_locked_est ? "  TCC" : "");
        } else {
            snprintf(buf, sizeof(buf), adv->tcc_locked_est ? "TCC LOCKED" : "TCC SLIP");
        }
        set_text_color(s_p8_ref_lbl, adv->tcc_locked_est ? COL_OK : COL_SEC);
        set_label_text(s_p8_ref_lbl, buf);
    } else {
        set_text_color(s_p8_band_lbl, COL_SEC);
        set_label_text(s_p8_band_lbl, "AUTO SHIFT ADVISOR");
        set_text_color(s_p8_ref_lbl, COL_SEC);
        set_label_text(s_p8_ref_lbl, "M5R 2.0L | JF016E");
    }
}

void koleos_ui_tick(const koleos_snapshot_t *snap, const koleos_fsm_t *fsm,
                    const koleos_ota_snapshot_t *ota, const koleos_stats_t *stats,
                    const koleos_tl_view_t *tl,
                    float roll_deg, float pitch_deg,
                    bool imu_valid, int hour_local, const char *rtc_time_str)
{
    const vehicle_telemetry_t *t;
    char buf[64];
    if (snap == NULL || fsm == NULL) {
        return;
    }
    update_tl_overlay(tl);
    if (koleos_ui_input_busy()) {
        return;
    }
    t = &snap->telem;
    apply_theme(t);
    if (!atomic_load(&s_boot_done)) {
        update_boot_anim();
        if (fsm->show_summary || fsm->fade_active || fsm->state == KOLEOS_FSM_SLEEP) {
            finish_boot_anim();
        }
    }
    if (!(fsm->fade_active || fsm->state == KOLEOS_FSM_SLEEP)) {
        apply_day_night(t, hour_local);
    }
    {
        bool ota_busy = (ota != NULL && (ota->active || ota->wifi_on));
        bool boot_ok = atomic_load(&s_boot_done);
        uint32_t tick_ms = lv_tick_get();
        int auto_pg = koleos_auto_page_step(&s_auto_page, t, fsm->show_summary, ota_busy,
                                            boot_ok, tick_ms);
        if (auto_pg >= 0 && auto_pg != s_page) {
            show_page(auto_pg);
        }
    }
    {
        uint32_t now_ui_ms = lv_tick_get();
        if (s_dial_mode != DIAL_MODE_PAGE && (int32_t)(now_ui_ms - s_dial_expire_ms) >= 0) {
            dial_exit_mode();
        } else if (s_dial_pill != NULL && !lv_obj_has_flag(s_dial_pill, LV_OBJ_FLAG_HIDDEN) &&
                   s_dial_pill_hide_ms != 0u && (int32_t)(now_ui_ms - s_dial_pill_hide_ms) >= 0) {
            set_obj_hidden(s_dial_pill, true);
            s_dial_pill_hide_ms = 0u;
        }
        if (tl != NULL && tl->preempt && s_dial_mode != DIAL_MODE_PAGE) {
            dial_exit_mode();
        }

        koleos_remote_action_t ract;
        while (koleos_ble_pop_remote_action(&ract)) {
            if (!atomic_load(&s_boot_done) || fsm->show_summary ||
                fsm->fade_active || fsm->state == KOLEOS_FSM_SLEEP) {
                continue;
            }
            if (tl != NULL && tl->preempt) {
                if (ract.type == KOLEOS_REMOTE_ACT_CLICK) {
                    on_tl_overlay_tap(NULL);
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_CLICK);
                }
                continue;
            }

            if (ract.type == KOLEOS_REMOTE_ACT_DIAL_CW || ract.type == KOLEOS_REMOTE_ACT_DIAL_CCW) {
                int dir = (ract.type == KOLEOS_REMOTE_ACT_DIAL_CW) ? 1 : -1;
                if (s_dial_mode == DIAL_MODE_FOCUS) {
                    lv_obj_t *items[DIAL_MAX_FOCUS_ITEMS];
                    int n = dial_collect_focus_items(s_page, items, DIAL_MAX_FOCUS_ITEMS);
                    if (n <= 0) {
                        dial_exit_mode();
                    } else {
                        s_dial_focus_idx = (s_dial_focus_idx + dir + n) % n;
                        dial_set_highlight(items[s_dial_focus_idx]);
                        s_dial_expire_ms = now_ui_ms + DIAL_FOCUS_TIMEOUT_MS;
                        char pbuf[32];
                        snprintf(pbuf, sizeof(pbuf), "SELECT %d/%d", s_dial_focus_idx + 1, n);
                        dial_show_pill(pbuf, now_ui_ms, DIAL_FOCUS_TIMEOUT_MS);
                        koleos_ble_dial_haptic(KOLEOS_HAPTIC_DETENT);
                    }
                } else if (s_dial_mode == DIAL_MODE_BRI) {
                    int base = (s_dial_bri_override >= 15)
                                   ? s_dial_bri_override
                                   : ((s_last_bri_sent >= 15) ? s_last_bri_sent : 80);
                    int nb = base + dir * DIAL_BRI_STEP_PCT;
                    if (nb < 15) {
                        nb = 15;
                    }
                    if (nb > 100) {
                        nb = 100;
                    }
                    s_dial_bri_override = nb;
                    s_dial_expire_ms = now_ui_ms + DIAL_BRI_TIMEOUT_MS;
                    char bbuf[24];
                    snprintf(bbuf, sizeof(bbuf), "BRI %d%%", nb);
                    dial_show_pill(bbuf, now_ui_ms, DIAL_BRI_TIMEOUT_MS);
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_DETENT);
                } else {
                    int next_pg = (s_page + dir + KOLEOS_PAGE_COUNT) % KOLEOS_PAGE_COUNT;
                    show_page(next_pg);
                    koleos_board_play_shift_beep();
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_DETENT);
                }
                continue;
            }

            if (ract.type == KOLEOS_REMOTE_ACT_CLICK) {
                if (s_dial_mode == DIAL_MODE_PAGE) {
                    lv_obj_t *items[DIAL_MAX_FOCUS_ITEMS];
                    int n = dial_collect_focus_items(s_page, items, DIAL_MAX_FOCUS_ITEMS);
                    if (n > 0) {
                        s_dial_mode = DIAL_MODE_FOCUS;
                        s_dial_focus_idx = 0;
                        dial_set_highlight(items[0]);
                        s_dial_expire_ms = now_ui_ms + DIAL_FOCUS_TIMEOUT_MS;
                        char pbuf[32];
                        snprintf(pbuf, sizeof(pbuf), "SELECT 1/%d", n);
                        dial_show_pill(pbuf, now_ui_ms, DIAL_FOCUS_TIMEOUT_MS);
                        koleos_ble_dial_haptic(KOLEOS_HAPTIC_CLICK);
                    } else {
                        int cur_bri = (s_dial_bri_override >= 15)
                                          ? s_dial_bri_override
                                          : ((s_last_bri_sent >= 15) ? s_last_bri_sent : 80);
                        s_dial_bri_override = cur_bri;
                        s_dial_mode = DIAL_MODE_BRI;
                        s_dial_expire_ms = now_ui_ms + DIAL_BRI_TIMEOUT_MS;
                        char bbuf[24];
                        snprintf(bbuf, sizeof(bbuf), "BRI %d%%", cur_bri);
                        dial_show_pill(bbuf, now_ui_ms, DIAL_BRI_TIMEOUT_MS);
                        koleos_ble_dial_haptic(KOLEOS_HAPTIC_CLICK);
                    }
                } else if (s_dial_mode == DIAL_MODE_FOCUS) {
                    lv_obj_t *target_obj = s_dial_focused_obj;
                    if (target_obj != NULL && !lv_obj_has_flag(target_obj, LV_OBJ_FLAG_HIDDEN)) {
                        int page_before = s_page;
                        lv_event_send(target_obj, LV_EVENT_CLICKED, NULL);
                        koleos_ble_dial_haptic(KOLEOS_HAPTIC_CONFIRM);
                        if (s_dial_mode != DIAL_MODE_FOCUS || s_page != page_before) {
                            continue;
                        }
                        s_dial_expire_ms = now_ui_ms + DIAL_FOCUS_TIMEOUT_MS;
                        lv_obj_t *items[DIAL_MAX_FOCUS_ITEMS];
                        int n = dial_collect_focus_items(s_page, items, DIAL_MAX_FOCUS_ITEMS);
                        if (n <= 0) {
                            dial_exit_mode();
                        } else {
                            if (s_dial_focus_idx >= n) {
                                s_dial_focus_idx = 0;
                            }
                            dial_set_highlight(items[s_dial_focus_idx]);
                            dial_show_pill("OK", now_ui_ms, 900u);
                        }
                    } else {
                        dial_exit_mode();
                    }
                } else if (s_dial_mode == DIAL_MODE_BRI) {
                    dial_exit_mode();
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_CONFIRM);
                }
                continue;
            }

            if (ract.type == KOLEOS_REMOTE_ACT_LONG_PRESS) {
                if (s_dial_mode == DIAL_MODE_FOCUS || s_dial_mode == DIAL_MODE_BRI) {
                    dial_exit_mode();
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_DETENT);
                } else if (s_page != 0) {
                    show_page(0);
                    koleos_board_play_shift_beep();
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_CONFIRM);
                } else {
                    s_dial_bri_override = -1;
                    dial_show_pill("BRI AUTO", now_ui_ms, 1200u);
                    koleos_ble_dial_haptic(KOLEOS_HAPTIC_CONFIRM);
                }
                continue;
            }

            int next_pg = s_page;
            if (ract.type == KOLEOS_REMOTE_ACT_NEXT_PAGE) {
                next_pg = (s_page + 1) % KOLEOS_PAGE_COUNT;
            } else if (ract.type == KOLEOS_REMOTE_ACT_PREV_PAGE) {
                next_pg = (s_page + KOLEOS_PAGE_COUNT - 1) % KOLEOS_PAGE_COUNT;
            } else if (ract.type == KOLEOS_REMOTE_ACT_HOME_P1) {
                next_pg = 0;
            } else if (ract.type == KOLEOS_REMOTE_ACT_GOTO_PAGE) {
                next_pg = (int)(ract.page_idx % KOLEOS_PAGE_COUNT);
            }
            if (next_pg != s_page) {
                show_page(next_pg);
                koleos_board_play_shift_beep();
                koleos_ble_dial_haptic(KOLEOS_HAPTIC_DETENT);
            }
        }
    }

    float rpm = t->rpm.valid ? t->rpm.value : 0.0f;
    float spd = t->speed_kmh.valid ? t->speed_kmh.value : 0.0f;
    s_disp_rpm = damp(s_disp_rpm, rpm);
    s_disp_speed = damp_speed(s_disp_speed, spd);
    if (t->coolant_c.valid) {
        s_disp_cool = damp(s_disp_cool, t->coolant_c.value);
    }

    int rpm_i = (int)(s_disp_rpm + 0.5f);
    if (rpm_i < 0) {
        rpm_i = 0;
    }
    if (rpm_i > 6500) {
        rpm_i = 6500;
    }
    if (!snap->fuel.show_dashes) {
        s_disp_fuel_pct = damp(s_disp_fuel_pct, snap->fuel.percent);
    }

    if (s_page == 0) {
        lv_arc_set_value(s_rpm_arc, rpm_i);
        set_arc_color(s_rpm_arc, rpm_arc_color_for_speed(s_disp_speed));

        const char *mode_name = koleos_p1_status_label(t);
#if CONFIG_KOLEOS_DEMO_MODE
        set_label_text(s_status, mode_name);
        set_text_color(s_status, s_theme.accent);
#else
        if (!snap->can_alive) {
            set_label_text(s_status, "NO LINK");
            set_text_color(s_status, COL_RED);
        } else {
            set_label_text(s_status, mode_name);
            set_text_color(s_status, s_theme.accent);
        }
#endif

        snprintf(buf, sizeof(buf), "%.0f", s_disp_speed);
        set_label_text(s_speed, t->speed_kmh.valid ? buf : "--");
        set_text_color(s_speed, t->speed_kmh.valid ? speed_text_color_for_speed(s_disp_speed) : COL_WHITE);
        set_label_text(s_gear, t->gear_valid ? koleos_gear_label(t->gear) : "-");

        if (t->coolant_c.valid && isfinite(s_disp_cool)) {
            snprintf(buf, sizeof(buf), "%ld°C", (long)lroundf(s_disp_cool));
            set_label_text(s_cool_val, buf);
            lv_color_t c = s_theme.accent;
            if (s_disp_cool >= COOLANT_CRIT_C) {
                c = COL_RED;
            } else if (s_disp_cool >= COOLANT_WARN_C) {
                c = COL_AMBER;
            }
            set_text_color(s_cool_val, c);
        } else {
            set_label_text(s_cool_val, "--°C");
            set_text_color(s_cool_val, s_theme.accent);
        }

        if (snap->fuel.show_dashes) {
            set_label_text(s_fuel_val, "-- L");
            set_text_color(s_fuel_val, s_theme.accent);
            lv_arc_set_value(s_fuel_arc, 0);
            set_arc_color(s_fuel_arc, s_theme.accent);
        } else {
            snprintf(buf, sizeof(buf), "%.0f L", snap->fuel.liters);
            set_label_text(s_fuel_val, buf);
            lv_color_t fc = s_theme.accent;
            if (snap->fuel.red) {
                fc = COL_RED;
            } else if (snap->fuel.percent <= FUEL_AMBER_PCT || snap->fuel.amber) {
                fc = COL_AMBER;
            }
            set_text_color(s_fuel_val, fc);
            set_arc_color(s_fuel_arc, fc);
            lv_arc_set_value(s_fuel_arc, (int)s_disp_fuel_pct);
        }

        /* Update style-specific extra metric & bar without rebuilding widgets. */
        {
            koleos_cluster_skin_t active_skin = koleos_resolve_p1_skin(t);
            int pedal_i = t->accel_pct.valid ? (int)lroundf(t->accel_pct.value) : 0;
            if (pedal_i < 0) {
                pedal_i = 0;
            }
            if (pedal_i > 100) {
                pedal_i = 100;
            }
            if (active_skin == KOLEOS_SKIN_ECO) {
                if (t->accel_pct.valid) {
                    snprintf(buf, sizeof(buf), "%d%%", pedal_i);
                } else {
                    snprintf(buf, sizeof(buf), "--%%");
                }
                set_label_text(s_p1_extra_val, buf);
                set_text_color(s_p1_extra_val, (pedal_i >= 45) ? COL_AMBER : s_theme.accent);
                float trq_nm = t->torque_nm.valid ? t->torque_nm.value : 0.0f;
                long trq_i = t->torque_nm.valid ? (long)lroundf(trq_nm) : 0;
                if (trq_i < -80) {
                    trq_i = -80;
                }
                if (trq_i > 200) {
                    trq_i = 200;
                }
                if (s_p1_bar) {
                    lv_bar_set_value(s_p1_bar, (int32_t)trq_i, LV_ANIM_OFF);
                    lv_color_t bar_col = (t->torque_nm.valid && trq_i < 0)
                        ? COL_INFO
                        : ((t->torque_nm.valid && trq_i >= 140) ? COL_AMBER : s_theme.accent);
                    lv_obj_set_style_bg_color(s_p1_bar, bar_col, LV_PART_INDICATOR);
                }
                if (s_p1_bar_cap) {
                    if (t->torque_nm.valid) {
                        snprintf(buf, sizeof(buf), "TRQ %ldNm", (long)lroundf(trq_nm));
                    } else {
                        snprintf(buf, sizeof(buf), "TRQ --Nm");
                    }
                    set_label_text(s_p1_bar_cap, buf);
                }
            } else if (active_skin == KOLEOS_SKIN_NORMAL) {
                if (t->rpm.valid) {
                    snprintf(buf, sizeof(buf), "%d", rpm_i);
                } else {
                    snprintf(buf, sizeof(buf), "--");
                }
                set_label_text(s_p1_extra_val, buf);
                set_text_color(s_p1_extra_val, s_theme.accent);
            } else if (active_skin == KOLEOS_SKIN_DYNAMIC) {
                if (t->torque_nm.valid) {
                    snprintf(buf, sizeof(buf), "%ldNm", (long)lroundf(t->torque_nm.value));
                } else {
                    snprintf(buf, sizeof(buf), "--Nm");
                }
                set_label_text(s_p1_extra_val, buf);
                set_text_color(s_p1_extra_val, s_theme.accent);
                if (s_p1_bar) {
                    lv_bar_set_value(s_p1_bar, pedal_i, LV_ANIM_OFF);
                    lv_obj_set_style_bg_color(s_p1_bar, (pedal_i >= 80) ? COL_RED : s_theme.accent, LV_PART_INDICATOR);
                }
            }
        }

        {
            axp2101_battery_t board_batt;
            koleos_board_copy_battery(&board_batt);
            axp2101_format_p1_footer(t->module_voltage_v.valid, t->module_voltage_v.value,
                                     t->odometer_km.valid, t->odometer_km.value, &board_batt, buf,
                                     sizeof(buf));
            set_label_text(s_footer, buf);
        }

        set_obj_hidden(s_warn_brake, !(t->brake_valid && t->brake_pressed));
        set_obj_hidden(s_warn_seatbelt, !(t->seatbelt_valid && t->seatbelt_unfastened));
        set_obj_hidden(s_warn_epb, !(t->epb_valid && t->epb_applied));
        {
            koleos_cruise_mode_t cm = t->cruise_valid ? t->cruise_mode : KOLEOS_CRUISE_OFF;
            bool show_cruise = (cm == KOLEOS_CRUISE_ON || cm == KOLEOS_CRUISE_LIMITER);
            if (cm != s_cruise_ui_mode) {
                s_cruise_ui_mode = cm;
                set_obj_hidden(s_warn_cruise_lbl, cm != KOLEOS_CRUISE_LIMITER);
                if (s_warn_cruise) {
                    lv_obj_invalidate(s_warn_cruise);
                }
            }
            set_obj_hidden(s_warn_cruise, !show_cruise);
        }
        {
            bool show_ss = t->start_stop_valid;
            bool ss_off = t->start_stop_off;
            if (ss_off != s_start_stop_ui_off) {
                s_start_stop_ui_off = ss_off;
                set_text_color(s_warn_start_stop_lbl, ss_off ? COL_AMBER : COL_OK);
                if (s_warn_start_stop) {
                    lv_obj_invalidate(s_warn_start_stop);
                }
            }
            set_obj_hidden(s_warn_start_stop, !show_ss);
        }
        {
            bool blink_on = ((lv_tick_get() % 700u) < 350u);
            bool haz = (t->hazard_valid && t->hazard_on);
            bool left_active = haz || (t->turn_left_valid && t->turn_left_on);
            bool right_active = haz || (t->turn_right_valid && t->turn_right_on);
            set_obj_hidden(s_turn_left, !(left_active && blink_on));
            set_obj_hidden(s_turn_right, !(right_active && blink_on));
        }
    }

    bool cvt_alert = t->cvt_oil_c.valid && t->cvt_oil_c.value >= CVT_ALERT_C;
    if (cvt_alert) {
        set_obj_hidden(s_alert, false);
        if (s_chime_armed) {
            koleos_board_chime();
            s_chime_armed = false;
        }
    } else {
        set_obj_hidden(s_alert, true);
        s_chime_armed = true;
    }

    bool fuel_low_alert = !snap->fuel.show_dashes &&
                          (snap->fuel.red || snap->fuel.amber || snap->fuel.percent <= FUEL_AMBER_PCT);
    if (fuel_low_alert) {
        lv_color_t pill_bg = snap->fuel.red ? COL_RED : COL_AMBER;
        lv_color_t pill_fg = snap->fuel.red ? COL_WHITE : COL_BG;
        set_bg_color(s_fuel_alert, pill_bg);
        set_text_color(s_fuel_alert_lbl, pill_fg);
        set_obj_hidden(s_fuel_alert, false);
    } else {
        set_obj_hidden(s_fuel_alert, true);
    }

    if (s_page == 1) {
        update_p2(t);
    }
    if (s_page == 3) {
        update_p4(t);
    }
    if (s_page == 4) {
        update_p6(t);
    }
    if (s_page == 5) {
        update_p7(stats);
    }
    if (ota != NULL) {
        bool need_full_redraw = false;
        if (ota->wifi_stop_seq != s_last_wifi_stop_seq) {
            s_last_wifi_stop_seq = ota->wifi_stop_seq;
            need_full_redraw = true;
        }
        if (s_last_ota_active && !ota->active) {
            need_full_redraw = true;
        }
        if (s_last_ota_state != -1 && s_last_ota_state != (int)ota->state &&
            (ota->state == KOLEOS_OTA_IDLE || ota->state == KOLEOS_OTA_ERROR)) {
            need_full_redraw = true;
        }
        s_last_ota_active = ota->active;
        s_last_ota_state = (int)ota->state;
        if (need_full_redraw && s_root) {
            lv_obj_invalidate(s_root);
        }
    }

    if (s_page == 6) {
        update_p5(ota, rtc_time_str);
    }
    {
        koleos_shift_advice_t adv;
        koleos_eval_shift(t, s_p8_shift_hint, &adv);
        if (adv.hint != s_p8_shift_hint) {
            if (adv.hint == KOLEOS_SHIFT_UP ||
                adv.hint == KOLEOS_SHIFT_UP_URGENT ||
                adv.hint == KOLEOS_SHIFT_DOWN) {
                koleos_board_play_shift_beep();
            }
        }
        s_p8_shift_hint = adv.hint;
        if (s_page == 7) {
            update_p8(t, &adv, rpm_i);
        }
    }

    if (imu_valid) {
        if (!isfinite(pitch_deg)) {
            pitch_deg = 0.0f;
        }
        if (!isfinite(roll_deg)) {
            roll_deg = 0.0f;
        }
        s_disp_pitch = damp(s_disp_pitch, pitch_deg);
        s_disp_roll = damp(s_disp_roll, roll_deg);
    }
    if (t->steer_deg.valid) {
        s_disp_steer = damp(s_disp_steer, t->steer_deg.value);
    }

    if (s_page == 2) {
        if (s_att_zero_flashing && (lv_tick_get() - s_att_zero_flash_ms) >= 1500u) {
            s_att_zero_flashing = false;
            if (s_att_zero) {
                set_border_color(s_att_zero, s_theme.accent);
                set_text_color(btn_label(s_att_zero), COL_WHITE);
                set_label_text(btn_label(s_att_zero), "ZERO");
            }
        }
        if (imu_valid) {
            snprintf(buf, sizeof(buf), "PITCH %+.1f°", s_disp_pitch);
            set_label_text(s_pitch_lbl, buf);
            snprintf(buf, sizeof(buf), "ROLL %+.1f°", s_disp_roll);
            set_label_text(s_roll_lbl, buf);
            update_crosshair(s_disp_pitch, s_disp_roll);
        } else {
            set_label_text(s_pitch_lbl, "PITCH --");
            set_label_text(s_roll_lbl, "ROLL --");
        }

        if (t->steer_deg.valid) {
            snprintf(buf, sizeof(buf), "STR %+.1f°", s_disp_steer);
            set_label_text(s_steer_val, buf);
            int sp = (int)(((s_disp_steer + 45.0f) / 90.0f) * 100.0f);
            if (sp < 0) {
                sp = 0;
            }
            if (sp > 100) {
                sp = 100;
            }
            lv_arc_set_value(s_steer_arc, sp);
        } else {
            set_label_text(s_steer_val, "STR --");
            lv_arc_set_value(s_steer_arc, 50);
        }

        unsigned soc = 0;
        bool soc_ok = t->battery_soc_pct.valid && isfinite(t->battery_soc_pct.value);
        if (soc_ok) {
            float soc_f = t->battery_soc_pct.value;
            if (soc_f < 0.0f) {
                soc_f = 0.0f;
            }
            if (soc_f > 100.0f) {
                soc_f = 100.0f;
            }
            soc = (unsigned)lroundf(soc_f);
        }
        if (t->module_voltage_v.valid && soc_ok) {
            snprintf(buf, sizeof(buf), "%.1fV  SOC %u%%", t->module_voltage_v.value, soc);
        } else if (t->module_voltage_v.valid) {
            snprintf(buf, sizeof(buf), "%.1fV  SOC --%%", t->module_voltage_v.value);
        } else {
            snprintf(buf, sizeof(buf), "--.-V  SOC --%%");
        }
        set_label_text(s_batt_line, buf);
        set_text_color(s_batt_line, COL_AMBER);

        {
            axp2101_battery_t board_batt;
            lv_color_t dev_color = COL_SEC;
            koleos_board_copy_battery(&board_batt);
            axp2101_format_p3_dev(&board_batt, buf, sizeof(buf));
            set_label_text(s_dev_batt, buf);
            switch (axp2101_display_level(&board_batt)) {
            case AXP2101_LEVEL_CHARGING:
                dev_color = s_theme.accent;
                break;
            case AXP2101_LEVEL_HIGH:
                dev_color = COL_OK;
                break;
            case AXP2101_LEVEL_MID:
                dev_color = COL_AMBER;
                break;
            case AXP2101_LEVEL_LOW:
                dev_color = COL_RED;
                break;
            case AXP2101_LEVEL_UNKNOWN:
            default:
                dev_color = COL_SEC;
                break;
            }
            set_text_color(s_dev_batt, dev_color);
        }

        if (t->cvt_oil_c.valid && isfinite(t->cvt_oil_c.value)) {
            snprintf(buf, sizeof(buf), "CVT %ld°C", (long)lroundf(t->cvt_oil_c.value));
            set_label_text(s_cvt_line, buf);
            set_text_color(s_cvt_line, t->cvt_oil_c.value >= CVT_ALERT_C ? COL_RED : COL_OK);
        } else {
            set_label_text(s_cvt_line, "CVT --°C");
            set_text_color(s_cvt_line, COL_OK);
        }
        if (t->speed_kmh.valid && isfinite(t->speed_kmh.value)) {
            snprintf(buf, sizeof(buf), "%d km/h", (int)(t->speed_kmh.value + 0.5f));
            set_label_text(s_cvt_spd_line, buf);
        } else {
            set_label_text(s_cvt_spd_line, "SPD --");
        }
    }

    if (fsm->show_summary) {
        set_obj_hidden(s_summary_bg, false);
        if (t->max_coolant_valid && isfinite(t->max_coolant_c)) {
            snprintf(buf, sizeof(buf), "MAX COOLANT  %ld°C", (long)lroundf(t->max_coolant_c));
        } else {
            snprintf(buf, sizeof(buf), "MAX COOLANT  --");
        }
        set_label_text(s_sum_cool, buf);
        if (t->max_cvt_valid && isfinite(t->max_cvt_c)) {
            snprintf(buf, sizeof(buf), "MAX CVT  %ld°C", (long)lroundf(t->max_cvt_c));
        } else {
            snprintf(buf, sizeof(buf), "MAX CVT  --");
        }
        set_label_text(s_sum_cvt, buf);
        if (t->trip_voltage_valid) {
            snprintf(buf, sizeof(buf), "BATT  %.1fV", t->trip_voltage_v);
        } else {
            snprintf(buf, sizeof(buf), "BATT  --");
        }
        set_label_text(s_sum_volt, buf);
    } else {
        set_obj_hidden(s_summary_bg, true);
    }

    if (!t->speed_kmh.valid || !isfinite(t->speed_kmh.value)) {
        s_overspeed_active = false;
    } else {
        if (!s_overspeed_active && t->speed_kmh.value > OVERSPEED_ON_KMH) {
            s_overspeed_active = true;
        } else if (s_overspeed_active && t->speed_kmh.value < OVERSPEED_OFF_KMH) {
            s_overspeed_active = false;
        }
    }
    bool show_overspeed = s_overspeed_active && atomic_load(&s_boot_done) &&
                          !fsm->show_summary && !fsm->fade_active &&
                          fsm->state != KOLEOS_FSM_SLEEP;
    if (show_overspeed) {
        /* Smooth ~600 ms red pulse around the circular AMOLED rim. */
        float phase = (float)(lv_tick_get() % 600u) * (6.2831853f / 600.0f);
        float k = 0.5f + 0.5f * sinf(phase);
        lv_opa_t ring_opa = (lv_opa_t)(56.0f + k * 199.0f);
        lv_opa_t glow_opa = (lv_opa_t)(16.0f + k * 112.0f);
        set_border_opa(s_overspeed_ring, ring_opa);
        set_border_opa(s_overspeed_glow, glow_opa);
        set_obj_hidden(s_overspeed_ring, false);
        set_obj_hidden(s_overspeed_glow, false);
    } else {
        set_obj_hidden(s_overspeed_ring, true);
        set_obj_hidden(s_overspeed_glow, true);
    }

    if (fsm->fade_active || fsm->state == KOLEOS_FSM_SLEEP) {
        koleos_shutdown_state_t ss;
        koleos_shutdown_eval(fsm->fade_pct, fsm->state == KOLEOS_FSM_SLEEP, &ss);
        set_obj_hidden(s_fade, false);
        set_bg_opa(s_fade, ss.bg_opa);
        bool logo_dirty = (s_fade_scale_pct != ss.scale_pct || s_fade_logo_opa != ss.logo_opa);
        s_fade_scale_pct = ss.scale_pct;
        s_fade_logo_opa = ss.logo_opa;
        if (s_fade_logo && logo_dirty) {
            lv_obj_invalidate(s_fade_logo);
        }
        if (s_fade_title && lv_obj_get_style_opa(s_fade_title, 0) != ss.logo_opa) {
            lv_obj_set_style_opa(s_fade_title, ss.logo_opa, 0);
        }
        if (s_fade_sub && lv_obj_get_style_opa(s_fade_sub, 0) != ss.logo_opa) {
            lv_obj_set_style_opa(s_fade_sub, ss.logo_opa, 0);
        }
    } else {
        set_obj_hidden(s_fade, true);
        set_bg_opa(s_fade, LV_OPA_TRANSP);
        s_fade_logo_opa = 0u;
        s_fade_scale_pct = 100u;
        if (s_fade_title && lv_obj_get_style_opa(s_fade_title, 0) != LV_OPA_TRANSP) {
            lv_obj_set_style_opa(s_fade_title, LV_OPA_TRANSP, 0);
        }
        if (s_fade_sub && lv_obj_get_style_opa(s_fade_sub, 0) != LV_OPA_TRANSP) {
            lv_obj_set_style_opa(s_fade_sub, LV_OPA_TRANSP, 0);
        }
    }
}
