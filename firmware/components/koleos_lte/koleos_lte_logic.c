#include "koleos_lte_logic.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==================== Line Framer ==================== */

void koleos_lte_line_init(koleos_lte_line_buf_t *lb)
{
    if (lb == NULL) {
        return;
    }
    memset(lb, 0, sizeof(*lb));
}

bool koleos_lte_line_push(koleos_lte_line_buf_t *lb, char ch,
                          char *out_line, size_t out_cap, size_t *out_len)
{
    if (lb == NULL) {
        return false;
    }
    if (ch == '\r') {
        return false;
    }
    if (ch == '\n') {
        bool emit = false;
        if (!lb->overflow && lb->len > 0u && out_line != NULL && out_cap > lb->len) {
            memcpy(out_line, lb->buf, lb->len);
            out_line[lb->len] = '\0';
            if (out_len != NULL) {
                *out_len = lb->len;
            }
            emit = true;
        }
        lb->len = 0u;
        lb->overflow = false;
        return emit;
    }
    if (lb->overflow) {
        return false;
    }
    if (lb->len + 1u >= KOLEOS_LTE_LINE_MAX) {
        lb->overflow = true;
        lb->len = 0u;
        return false;
    }
    lb->buf[lb->len++] = ch;
    return false;
}

/* ==================== Minimal Zero-Alloc JSON Helpers ==================== */

static const char *skip_ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

static bool json_find_key(const char *json, size_t len, const char *key,
                          const char **out_val, const char **out_end)
{
    if (json == NULL || key == NULL || out_val == NULL || out_end == NULL) {
        return false;
    }
    const char *p = json;
    const char *end = json + len;
    size_t klen = strlen(key);

    p = skip_ws(p, end);
    if (p >= end || *p != '{') {
        return false;
    }
    p++;

    while (p < end) {
        p = skip_ws(p, end);
        if (p >= end || *p == '}') {
            return false;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"') {
            return false;
        }
        p++;
        const char *ks = p;
        while (p < end && *p != '"') {
            if (*p == '\\' && (p + 1) < end) {
                p += 2;
                continue;
            }
            p++;
        }
        if (p >= end) {
            return false;
        }
        size_t cur_klen = (size_t)(p - ks);
        p++; /* closing quote */
        p = skip_ws(p, end);
        if (p >= end || *p != ':') {
            return false;
        }
        p++;
        p = skip_ws(p, end);
        if (p >= end) {
            return false;
        }

        const char *vs = p;
        if (*p == '"') {
            p++;
            while (p < end && *p != '"') {
                if (*p == '\\' && (p + 1) < end) {
                    p += 2;
                    continue;
                }
                p++;
            }
            if (p >= end) {
                return false;
            }
            p++;
        } else if (*p == '{' || *p == '[') {
            char open = *p;
            char close = (open == '{') ? '}' : ']';
            int depth = 0;
            bool in_str = false;
            while (p < end) {
                char c = *p++;
                if (in_str) {
                    if (c == '\\' && p < end) {
                        p++;
                    } else if (c == '"') {
                        in_str = false;
                    }
                    continue;
                }
                if (c == '"') {
                    in_str = true;
                } else if (c == open) {
                    depth++;
                } else if (c == close) {
                    depth--;
                    if (depth == 0) {
                        break;
                    }
                }
            }
            if (depth != 0) {
                return false;
            }
        } else {
            while (p < end && *p != ',' && *p != '}' && !isspace((unsigned char)*p)) {
                p++;
            }
        }

        if (cur_klen == klen && memcmp(ks, key, klen) == 0) {
            *out_val = vs;
            *out_end = p;
            return true;
        }
    }
    return false;
}

static bool json_parse_string(const char *vs, const char *ve, char *out, size_t out_cap)
{
    if (vs == NULL || ve == NULL || out == NULL || out_cap == 0u) {
        return false;
    }
    if ((ve - vs) < 2 || vs[0] != '"' || ve[-1] != '"') {
        return false;
    }
    const char *p = vs + 1;
    const char *end = ve - 1;
    size_t n = 0u;
    while (p < end && n + 1u < out_cap) {
        if (*p == '\\' && (p + 1) < end) {
            p++;
        }
        out[n++] = *p++;
    }
    out[n] = '\0';
    return true;
}

static bool json_is_null(const char *vs, const char *ve)
{
    return (vs != NULL && ve != NULL && (ve - vs) == 4 && memcmp(vs, "null", 4) == 0);
}

static bool json_parse_double(const char *vs, const char *ve, double *out)
{
    if (vs == NULL || ve == NULL || out == NULL || vs >= ve || json_is_null(vs, ve)) {
        return false;
    }
    char tmp[48];
    size_t n = (size_t)(ve - vs);
    if (n == 0u || n >= sizeof(tmp)) {
        return false;
    }
    memcpy(tmp, vs, n);
    tmp[n] = '\0';
    char *ep = NULL;
    double v = strtod(tmp, &ep);
    if (ep != tmp + n || !isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

static bool json_parse_int(const char *vs, const char *ve, int *out)
{
    if (vs == NULL || ve == NULL || out == NULL || vs >= ve || json_is_null(vs, ve)) {
        return false;
    }
    char tmp[32];
    size_t n = (size_t)(ve - vs);
    if (n == 0u || n >= sizeof(tmp)) {
        return false;
    }
    memcpy(tmp, vs, n);
    tmp[n] = '\0';
    char *ep = NULL;
    long v = strtol(tmp, &ep, 10);
    if (ep != tmp + n) {
        return false;
    }
    *out = (int)v;
    return true;
}

/* ==================== ISO-8601 UTC -> Local Calendar ==================== */

static bool is_leap_year(int y)
{
    return ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
}

static int days_in_month(int y, int m)
{
    static const int k_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && is_leap_year(y)) {
        return 29;
    }
    if (m >= 1 && m <= 12) {
        return k_days[m - 1];
    }
    return 30;
}

static int calc_dotw(int y, int m, int d)
{
    /* Tomohiko Sakamoto's algorithm: returns 0=Sunday .. 6=Saturday */
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) {
        y -= 1;
    }
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

bool koleos_lte_parse_iso_utc_to_local(const char *utc, int tz_offset_hours,
                                       koleos_lte_datetime_t *out)
{
    if (utc == NULL || out == NULL) {
        return false;
    }
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    if (sscanf(utc, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) != 6) {
        return false;
    }
    if (y < 2024 || y > 2099 || mo < 1 || mo > 12 ||
        d < 1 || d > days_in_month(y, mo) ||
        h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) {
        return false;
    }

    h += tz_offset_hours;
    while (h >= 24) {
        h -= 24;
        d++;
        if (d > days_in_month(y, mo)) {
            d = 1;
            mo++;
            if (mo > 12) {
                mo = 1;
                y++;
            }
        }
    }
    while (h < 0) {
        h += 24;
        d--;
        if (d < 1) {
            mo--;
            if (mo < 1) {
                mo = 12;
                y--;
            }
            d = days_in_month(y, mo);
        }
    }
    if (y < 2024 || y > 2099) {
        return false;
    }

    out->year = y;
    out->month = mo;
    out->day = d;
    out->hour = h;
    out->min = mi;
    out->sec = s;
    out->dotw = calc_dotw(y, mo, d);
    return true;
}

/* ==================== Downlink Parser ==================== */

static bool parse_gps_frame(const char *line, size_t len, uint32_t now_ms,
                            koleos_lte_gps_t *g)
{
    memset(g, 0, sizeof(*g));
    const char *vs = NULL, *ve = NULL;

    int fix_i = 0;
    if (json_find_key(line, len, "fix", &vs, &ve) && json_parse_int(vs, ve, &fix_i)) {
        g->fix = (fix_i != 0);
    }

    char src_str[16] = {0};
    if (json_find_key(line, len, "src", &vs, &ve) &&
        json_parse_string(vs, ve, src_str, sizeof(src_str))) {
        if (strcmp(src_str, "bds") == 0) {
            g->src = KOLEOS_GPS_SRC_BDS;
        } else if (strcmp(src_str, "lbs") == 0) {
            g->src = KOLEOS_GPS_SRC_LBS;
        } else {
            g->src = KOLEOS_GPS_SRC_NONE;
        }
    }

    double dv = 0.0;
    if (json_find_key(line, len, "lat", &vs, &ve) && json_parse_double(vs, ve, &dv) &&
        dv >= -90.0 && dv <= 90.0) {
        g->lat_valid = true;
        g->lat = dv;
    }
    if (json_find_key(line, len, "lon", &vs, &ve) && json_parse_double(vs, ve, &dv) &&
        dv >= -180.0 && dv <= 180.0) {
        g->lon_valid = true;
        g->lon = dv;
    }
    /* Never treat exact (0,0) as a valid vehicle fix. */
    if (g->lat_valid && g->lon_valid && fabs(g->lat) < 0.0001 && fabs(g->lon) < 0.0001) {
        g->lat_valid = false;
        g->lon_valid = false;
        g->fix = false;
    }
    if (json_find_key(line, len, "spd", &vs, &ve) && json_parse_double(vs, ve, &dv) &&
        dv >= 0.0 && dv <= 400.0) {
        g->spd_valid = true;
        g->spd_kmh = (float)dv;
    }
    if (json_find_key(line, len, "alt", &vs, &ve) && json_parse_double(vs, ve, &dv) &&
        dv >= -500.0 && dv <= 12000.0) {
        g->alt_valid = true;
        g->alt_m = (float)dv;
    }
    if (json_find_key(line, len, "hdg", &vs, &ve) && json_parse_double(vs, ve, &dv) &&
        dv >= 0.0 && dv <= 360.0) {
        g->hdg_valid = true;
        g->hdg_deg = (float)dv;
    }
    int sat_i = 0;
    if (json_find_key(line, len, "sat", &vs, &ve) && json_parse_int(vs, ve, &sat_i)) {
        if (sat_i < 0) {
            sat_i = 0;
        } else if (sat_i > 99) {
            sat_i = 99;
        }
        g->sat = (uint8_t)sat_i;
    }
    if (json_find_key(line, len, "utc", &vs, &ve) && !json_is_null(vs, ve) &&
        json_parse_string(vs, ve, g->utc, sizeof(g->utc)) && g->utc[0] != '\0') {
        g->utc_valid = true;
        g->local_dt_valid = koleos_lte_parse_iso_utc_to_local(
            g->utc, KOLEOS_LTE_RTC_TZ_OFFSET_HOURS, &g->local_dt);
    }

    g->valid = true;
    g->last_rx_ms = now_ms;
    return true;
}

static bool parse_lte_frame(const char *line, size_t len, uint32_t now_ms,
                            koleos_lte_status_t *st)
{
    memset(st, 0, sizeof(*st));
    st->csq = 99;
    const char *vs = NULL, *ve = NULL;
    int iv = 0;

    if (json_find_key(line, len, "csq", &vs, &ve) && json_parse_int(vs, ve, &iv)) {
        if ((iv >= 0 && iv <= 31) || iv == 99) {
            st->csq = iv;
        }
    }
    if (json_find_key(line, len, "reg", &vs, &ve) && json_parse_int(vs, ve, &iv)) {
        st->reg = (iv != 0);
    }
    if (json_find_key(line, len, "mqtt", &vs, &ve) && json_parse_int(vs, ve, &iv)) {
        st->mqtt = (iv != 0);
    }
    if (json_find_key(line, len, "qlen", &vs, &ve) && json_parse_int(vs, ve, &iv)) {
        st->qlen = (iv < 0) ? 0u : (uint32_t)iv;
    }

    st->valid = true;
    st->last_rx_ms = now_ms;
    return true;
}

bool koleos_lte_parse_line(const char *line, size_t len, uint32_t now_ms,
                           koleos_lte_rx_t *out)
{
    if (line == NULL || len < 2u || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char *vs = NULL, *ve = NULL;
    char type_str[16] = {0};
    if (!json_find_key(line, len, "t", &vs, &ve) ||
        !json_parse_string(vs, ve, type_str, sizeof(type_str))) {
        return false;
    }
    if (strcmp(type_str, "gps") == 0) {
        out->type = KOLEOS_LTE_RX_GPS;
        return parse_gps_frame(line, len, now_ms, &out->gps);
    }
    if (strcmp(type_str, "lte") == 0) {
        out->type = KOLEOS_LTE_RX_LTE;
        return parse_lte_frame(line, len, now_ms, &out->lte);
    }
    return false;
}

/* ==================== Labels ==================== */

const char *koleos_gps_src_label(koleos_gps_src_t src)
{
    switch (src) {
    case KOLEOS_GPS_SRC_BDS:
        return "bds";
    case KOLEOS_GPS_SRC_LBS:
        return "lbs";
    default:
        return "none";
    }
}

const char *koleos_lte_alert_code_label(koleos_lte_alert_code_t code)
{
    switch (code) {
    case KOLEOS_LTE_ALERT_CVT_HOT:
        return "CVT_HOT";
    case KOLEOS_LTE_ALERT_CLT_HOT:
        return "CLT_HOT";
    case KOLEOS_LTE_ALERT_TPMS_LOW:
        return "TPMS_LOW";
    case KOLEOS_LTE_ALERT_TPMS_OFFLINE:
        return "TPMS_OFFLINE";
    case KOLEOS_LTE_ALERT_FUEL_LOW:
        return "FUEL_LOW";
    case KOLEOS_LTE_ALERT_LOW_BAT_12V:
        return "LOW_BAT_12V";
    default:
        return "UNKNOWN";
    }
}

/* ==================== Uplink Formatters ==================== */

static bool append_fmt(char *out, size_t cap, size_t *pos, const char *fmt, ...)
{
    if (*pos >= cap) {
        return false;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= (cap - *pos)) {
        return false;
    }
    *pos += (size_t)n;
    return true;
}

static bool append_sig_f(char *out, size_t cap, size_t *pos, const char *key,
                         bool valid, float val, int decimals)
{
    if (!valid || !isfinite(val)) {
        return append_fmt(out, cap, pos, ",\"%s\":null", key);
    }
    if (decimals <= 0) {
        return append_fmt(out, cap, pos, ",\"%s\":%d", key, (int)lroundf(val));
    }
    return append_fmt(out, cap, pos, ",\"%s\":%.*f", key, decimals, (double)val);
}

int koleos_lte_format_tel(char *out, size_t out_cap, uint32_t seq,
                          const vehicle_telemetry_t *t,
                          const koleos_fuel_view_t *fuel,
                          int dev_bat_pct)
{
    if (out == NULL || out_cap == 0u || t == NULL) {
        return -1;
    }
    /* Map internal wheel indices to protocol order [FL, FR, RL, RR]. */
    static const uint8_t k_wheel_order[4] = {
        KOLEOS_TIRE_FL, KOLEOS_TIRE_FR, KOLEOS_TIRE_RL, KOLEOS_TIRE_RR
    };

    size_t pos = 0u;
    if (!append_fmt(out, out_cap, &pos, "{\"t\":\"tel\",\"seq\":%u", (unsigned)seq)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "spd", t->speed_kmh.valid, t->speed_kmh.value, 1)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "rpm", t->rpm.valid, t->rpm.value, 0)) {
        return -1;
    }
    const char *gear = t->gear_valid ? koleos_gear_label(t->gear) : "--";
    if (!append_fmt(out, out_cap, &pos, ",\"gear\":\"%s\"", gear)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "clt", t->coolant_c.valid, t->coolant_c.value, 0)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "cvt", t->cvt_oil_c.valid, t->cvt_oil_c.value, 0)) {
        return -1;
    }

    bool fuel_ok = (fuel != NULL && fuel->show_numeric &&
                    isfinite(fuel->liters) && isfinite(fuel->percent));
    if (!append_sig_f(out, out_cap, &pos, "fuel_l",
                      fuel_ok ? true : t->fuel_raw_l.valid,
                      fuel_ok ? fuel->liters : t->fuel_raw_l.value, 1)) {
        return -1;
    }
    float fuel_pct_val = fuel_ok ? fuel->percent
                                 : koleos_fuel_percent(t->fuel_raw_l.value, KOLEOS_TANK_CAPACITY_L);
    bool fuel_pct_ok = fuel_ok || t->fuel_raw_l.valid;
    if (!append_sig_f(out, out_cap, &pos, "fuel_pct", fuel_pct_ok, fuel_pct_val, 1)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "v12", t->module_voltage_v.valid,
                      t->module_voltage_v.value, 2)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "soc", t->battery_soc_pct.valid,
                      t->battery_soc_pct.value, 0)) {
        return -1;
    }
    if (t->odometer_km.valid) {
        if (!append_fmt(out, out_cap, &pos, ",\"odo\":%u", (unsigned)t->odometer_km.value)) {
            return -1;
        }
    } else {
        if (!append_fmt(out, out_cap, &pos, ",\"odo\":null")) {
            return -1;
        }
    }
    if (!append_sig_f(out, out_cap, &pos, "steer", t->steer_deg.valid, t->steer_deg.value, 1)) {
        return -1;
    }

    /* tpms_bar: [FL, FR, RL, RR] */
    if (!append_fmt(out, out_cap, &pos, ",\"tpms_bar\":[")) {
        return -1;
    }
    for (int i = 0; i < 4; ++i) {
        const koleos_tire_t *w = &t->tire[k_wheel_order[i]];
        if (i > 0 && !append_fmt(out, out_cap, &pos, ",")) {
            return -1;
        }
        if (w->online && w->pressure_valid && isfinite(w->pressure_bar)) {
            if (!append_fmt(out, out_cap, &pos, "%.2f", (double)w->pressure_bar)) {
                return -1;
            }
        } else if (!append_fmt(out, out_cap, &pos, "null")) {
            return -1;
        }
    }

    /* tpms_c: [FL, FR, RL, RR] */
    if (!append_fmt(out, out_cap, &pos, "],\"tpms_c\":[")) {
        return -1;
    }
    for (int i = 0; i < 4; ++i) {
        const koleos_tire_t *w = &t->tire[k_wheel_order[i]];
        if (i > 0 && !append_fmt(out, out_cap, &pos, ",")) {
            return -1;
        }
        if (w->online && w->temp_valid && isfinite(w->temp_c)) {
            if (!append_fmt(out, out_cap, &pos, "%d", (int)lroundf(w->temp_c))) {
                return -1;
            }
        } else if (!append_fmt(out, out_cap, &pos, "null")) {
            return -1;
        }
    }

    /* tpms_st: [FL, FR, RL, RR] */
    if (!append_fmt(out, out_cap, &pos, "],\"tpms_st\":[")) {
        return -1;
    }
    for (int i = 0; i < 4; ++i) {
        const koleos_tire_t *w = &t->tire[k_wheel_order[i]];
        if (i > 0 && !append_fmt(out, out_cap, &pos, ",")) {
            return -1;
        }
        if (!append_fmt(out, out_cap, &pos, "%u", (unsigned)w->status)) {
            return -1;
        }
    }
    if (!append_fmt(out, out_cap, &pos, "]")) {
        return -1;
    }

    if (t->imu_valid && isfinite(t->lat_g) && isfinite(t->lon_g)) {
        if (!append_fmt(out, out_cap, &pos, ",\"g\":[%.2f,%.2f]",
                        (double)t->lat_g, (double)t->lon_g)) {
            return -1;
        }
    }
    if (dev_bat_pct >= 0 && dev_bat_pct <= 100) {
        if (!append_fmt(out, out_cap, &pos, ",\"dev_bat\":%d", dev_bat_pct)) {
            return -1;
        }
    } else {
        if (!append_fmt(out, out_cap, &pos, ",\"dev_bat\":null")) {
            return -1;
        }
    }
    if (!append_fmt(out, out_cap, &pos, "}\n")) {
        return -1;
    }
    return (int)pos;
}

int koleos_lte_format_alert(char *out, size_t out_cap, uint32_t seq,
                            koleos_lte_alert_code_t code,
                            bool has_val, float val)
{
    if (out == NULL || out_cap == 0u) {
        return -1;
    }
    size_t pos = 0u;
    if (!append_fmt(out, out_cap, &pos, "{\"t\":\"evt\",\"seq\":%u,\"k\":\"alert\",\"code\":\"%s\"",
                    (unsigned)seq, koleos_lte_alert_code_label(code))) {
        return -1;
    }
    if (has_val && isfinite(val)) {
        if (!append_fmt(out, out_cap, &pos, ",\"val\":%.2f", (double)val)) {
            return -1;
        }
    }
    if (!append_fmt(out, out_cap, &pos, "}\n")) {
        return -1;
    }
    return (int)pos;
}

int koleos_lte_format_trip_end(char *out, size_t out_cap, uint32_t seq,
                               const vehicle_telemetry_t *t)
{
    if (out == NULL || out_cap == 0u || t == NULL) {
        return -1;
    }
    size_t pos = 0u;
    if (!append_fmt(out, out_cap, &pos, "{\"t\":\"evt\",\"seq\":%u,\"k\":\"trip_end\"",
                    (unsigned)seq)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "max_clt", t->max_coolant_valid, t->max_coolant_c, 0)) {
        return -1;
    }
    if (!append_sig_f(out, out_cap, &pos, "max_cvt", t->max_cvt_valid, t->max_cvt_c, 0)) {
        return -1;
    }
    bool v_ok = t->module_voltage_v.valid || t->trip_voltage_valid;
    float v_val = t->module_voltage_v.valid ? t->module_voltage_v.value : t->trip_voltage_v;
    if (!append_sig_f(out, out_cap, &pos, "v12", v_ok, v_val, 2)) {
        return -1;
    }
    if (t->odometer_km.valid) {
        if (!append_fmt(out, out_cap, &pos, ",\"odo\":%u", (unsigned)t->odometer_km.value)) {
            return -1;
        }
    } else {
        if (!append_fmt(out, out_cap, &pos, ",\"odo\":null")) {
            return -1;
        }
    }
    if (!append_fmt(out, out_cap, &pos, "}\n")) {
        return -1;
    }
    return (int)pos;
}

int koleos_lte_format_pwr(char *out, size_t out_cap, bool park)
{
    if (out == NULL || out_cap == 0u) {
        return -1;
    }
    int n = snprintf(out, out_cap, "{\"t\":\"pwr\",\"mode\":\"%s\"}\n", park ? "park" : "run");
    if (n < 0 || (size_t)n >= out_cap) {
        return -1;
    }
    return n;
}

/* ==================== Edge-Triggered Alerts ==================== */

void koleos_lte_alerts_init(koleos_lte_alert_tracker_t *tr)
{
    if (tr == NULL) {
        return;
    }
    memset(tr, 0, sizeof(*tr));
}

static void emit_edge(bool *active, bool cond_on, bool cond_clear,
                      koleos_lte_alert_code_t code, bool has_val, float val,
                      koleos_lte_alert_event_t *out, size_t cap, size_t *count)
{
    if (!(*active) && cond_on) {
        *active = true;
        if (out != NULL && *count < cap) {
            out[*count].code = code;
            out[*count].has_val = has_val;
            out[*count].val = val;
            (*count)++;
        }
    } else if (*active && cond_clear) {
        *active = false;
    }
}

size_t koleos_lte_alerts_check(koleos_lte_alert_tracker_t *tr,
                               const vehicle_telemetry_t *t,
                               const koleos_fuel_view_t *fuel,
                               koleos_lte_alert_event_t *out,
                               size_t out_cap)
{
    if (tr == NULL || t == NULL) {
        return 0u;
    }
    size_t count = 0u;

    /* CVT oil temp */
    if (t->cvt_oil_c.valid && isfinite(t->cvt_oil_c.value)) {
        emit_edge(&tr->active[KOLEOS_LTE_ALERT_CVT_HOT],
                  t->cvt_oil_c.value >= KOLEOS_LTE_ALERT_CVT_HOT_C,
                  t->cvt_oil_c.value < KOLEOS_LTE_ALERT_CVT_CLEAR_C,
                  KOLEOS_LTE_ALERT_CVT_HOT, true, t->cvt_oil_c.value,
                  out, out_cap, &count);
    }

    /* Engine coolant temp */
    if (t->coolant_c.valid && isfinite(t->coolant_c.value)) {
        emit_edge(&tr->active[KOLEOS_LTE_ALERT_CLT_HOT],
                  t->coolant_c.value >= KOLEOS_LTE_ALERT_CLT_HOT_C,
                  t->coolant_c.value < KOLEOS_LTE_ALERT_CLT_CLEAR_C,
                  KOLEOS_LTE_ALERT_CLT_HOT, true, t->coolant_c.value,
                  out, out_cap, &count);
    }

    /* TPMS: only arm offline detection once at least one TPMS frame has been received */
    if (t->passive_tpms_us != 0u) {
        tr->tpms_seen = true;
    }
    if (tr->tpms_seen) {
        bool any_offline = false;
        bool any_low = false;
        float min_bar = 99.0f;
        bool have_press = false;
        for (int i = 0; i < KOLEOS_TIRE_COUNT; ++i) {
            const koleos_tire_t *w = &t->tire[i];
            if (!w->online) {
                any_offline = true;
            } else if (w->pressure_valid && isfinite(w->pressure_bar)) {
                have_press = true;
                if (w->pressure_bar < min_bar) {
                    min_bar = w->pressure_bar;
                }
                if (w->pressure_bar < KOLEOS_LTE_ALERT_TPMS_LOW_BAR) {
                    any_low = true;
                }
            }
        }
        emit_edge(&tr->active[KOLEOS_LTE_ALERT_TPMS_OFFLINE],
                  any_offline, !any_offline,
                  KOLEOS_LTE_ALERT_TPMS_OFFLINE, false, 0.0f,
                  out, out_cap, &count);
        if (have_press) {
            emit_edge(&tr->active[KOLEOS_LTE_ALERT_TPMS_LOW],
                      any_low, min_bar >= KOLEOS_LTE_ALERT_TPMS_CLEAR_BAR,
                      KOLEOS_LTE_ALERT_TPMS_LOW, true, min_bar,
                      out, out_cap, &count);
        }
    }

    /* Low fuel (<15% on filtered fuel view) */
    if (fuel != NULL && fuel->show_numeric && isfinite(fuel->percent)) {
        emit_edge(&tr->active[KOLEOS_LTE_ALERT_FUEL_LOW],
                  fuel->percent < KOLEOS_LTE_ALERT_FUEL_LOW_PCT,
                  fuel->percent >= KOLEOS_LTE_ALERT_FUEL_CLEAR_PCT,
                  KOLEOS_LTE_ALERT_FUEL_LOW, true, fuel->percent,
                  out, out_cap, &count);
    }

    /* Low 12V car battery (<11.8V) */
    if (t->module_voltage_v.valid && isfinite(t->module_voltage_v.value) &&
        t->module_voltage_v.value > 5.0f) {
        emit_edge(&tr->active[KOLEOS_LTE_ALERT_LOW_BAT_12V],
                  t->module_voltage_v.value < KOLEOS_LTE_ALERT_V12_LOW_V,
                  t->module_voltage_v.value >= KOLEOS_LTE_ALERT_V12_CLEAR_V,
                  KOLEOS_LTE_ALERT_LOW_BAT_12V, true, t->module_voltage_v.value,
                  out, out_cap, &count);
    }

    return count;
}
