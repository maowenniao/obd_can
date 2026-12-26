#include "koleos_stats.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static void ensure_day(koleos_stats_t *s, uint32_t ymd)
{
    if (s->count == 0) {
        memset(&s->days[0], 0, sizeof(s->days[0]));
        s->days[0].ymd = ymd;
        s->count = 1u;
        return;
    }

    koleos_day_stat_t *cur = &s->days[s->count - 1u];
    if (ymd == 0u || cur->ymd == ymd) {
        return;
    }

    if (cur->ymd == 0u) {
        cur->ymd = ymd;
        s->dirty = true;
        s->sd_dirty = true;
        return;
    }

    if (s->count < KOLEOS_STATS_DAYS) {
        s->count++;
    } else {
        memmove(&s->days[0], &s->days[1],
                sizeof(s->days[0]) * (KOLEOS_STATS_DAYS - 1u));
    }
    memset(&s->days[s->count - 1u], 0, sizeof(s->days[0]));
    s->days[s->count - 1u].ymd = ymd;
    s->frac_m = 0.0f;
    s->frac_ms = 0u;
    s->trip_active = false;
    s->trip_distance_m = 0u;
    s->trip_sec = 0u;
    s->dirty = true;
        s->sd_dirty = true;
}

void koleos_stats_init(koleos_stats_t *s)
{
    if (s == NULL) {
        return;
    }
    memset(s, 0, sizeof(*s));
}

void koleos_stats_tick(koleos_stats_t *s, uint32_t now_ms, uint32_t ymd,
                       bool speed_valid, float speed_kmh,
                       bool rpm_valid, float rpm)
{
    if (s == NULL) {
        return;
    }
    ensure_day(s, ymd);

    if (!s->have_tick) {
        s->last_tick_ms = now_ms;
        s->have_tick = true;
        return;
    }

    uint32_t dt_ms = (now_ms >= s->last_tick_ms) ? (now_ms - s->last_tick_ms) : 0u;
    s->last_tick_ms = now_ms;
    if (dt_ms == 0u) {
        return;
    }
    if (dt_ms > 2000u) {
        dt_ms = 2000u;
    }

    float spd = 0.0f;
    if (speed_valid && isfinite(speed_kmh) && speed_kmh >= 0.0f) {
        spd = (speed_kmh > 260.0f) ? 260.0f : speed_kmh;
    }
    bool moving = speed_valid && isfinite(speed_kmh) && spd >= 1.5f;
    bool engine_on = rpm_valid && isfinite(rpm) && rpm >= 300.0f;
    bool driving = moving || engine_on;

    koleos_day_stat_t *today = &s->days[s->count - 1u];

    if (driving) {
        s->off_idle_ms = 0u;
        s->frac_ms += dt_ms;
        while (s->frac_ms >= 1000u) {
            s->frac_ms -= 1000u;
            today->drive_sec++;
            s->trip_sec++;
            s->dirty = true;
        s->sd_dirty = true;
        }
    } else {
        s->off_idle_ms += dt_ms;
        if (s->off_idle_ms >= 5000u) {
            s->trip_active = false;
            s->trip_distance_m = 0u;
            s->trip_sec = 0u;
        }
    }

    if (moving) {
        float dm = (spd / 3.6f) * ((float)dt_ms * 0.001f);
        s->frac_m += dm;
        if (s->frac_m >= 1.0f) {
            uint32_t whole_m = (uint32_t)s->frac_m;
            s->frac_m -= (float)whole_m;
            today->distance_m += whole_m;
            s->trip_distance_m += whole_m;
            s->dirty = true;
        s->sd_dirty = true;
        }

        uint16_t spd_x10 = (uint16_t)lroundf(spd * 10.0f);
        if (spd_x10 > today->max_speed_x10) {
            today->max_speed_x10 = spd_x10;
            s->dirty = true;
        s->sd_dirty = true;
        }

        if (!s->trip_active && spd >= 3.0f) {
            s->trip_active = true;
            today->trips++;
            s->dirty = true;
        s->sd_dirty = true;
        }
    }
}

const koleos_day_stat_t *koleos_stats_today(const koleos_stats_t *s)
{
    if (s == NULL || s->count == 0u) {
        return NULL;
    }
    return &s->days[s->count - 1u];
}

void koleos_stats_week_totals(const koleos_stats_t *s,
                              uint32_t *out_dist_m,
                              uint32_t *out_drive_sec,
                              uint16_t *out_max_speed_x10)
{
    uint32_t dist = 0u;
    uint32_t sec = 0u;
    uint16_t max_spd = 0u;
    if (s != NULL) {
        for (uint8_t i = 0u; i < s->count && i < KOLEOS_STATS_DAYS; ++i) {
            dist += s->days[i].distance_m;
            sec += s->days[i].drive_sec;
            if (s->days[i].max_speed_x10 > max_spd) {
                max_spd = s->days[i].max_speed_x10;
            }
        }
    }
    if (out_dist_m) {
        *out_dist_m = dist;
    }
    if (out_drive_sec) {
        *out_drive_sec = sec;
    }
    if (out_max_speed_x10) {
        *out_max_speed_x10 = max_spd;
    }
}

float koleos_stats_avg_kmh(const koleos_day_stat_t *d)
{
    if (d == NULL || d->drive_sec < 10u || d->distance_m == 0u) {
        return 0.0f;
    }
    return ((float)d->distance_m / 1000.0f) / ((float)d->drive_sec / 3600.0f);
}

void koleos_stats_reset_today(koleos_stats_t *s, uint32_t ymd)
{
    if (s == NULL) {
        return;
    }
    ensure_day(s, ymd);
    koleos_day_stat_t *today = &s->days[s->count - 1u];
    memset(today, 0, sizeof(*today));
    today->ymd = ymd;
    s->frac_m = 0.0f;
    s->frac_ms = 0u;
    s->trip_active = false;
    s->trip_distance_m = 0u;
    s->trip_sec = 0u;
    s->dirty = true;
        s->sd_dirty = true;
}

void koleos_stats_export_blob(const koleos_stats_t *s, koleos_stats_blob_t *out)
{
    if (s == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->magic = KOLEOS_STATS_BLOB_MAGIC;
    out->version = KOLEOS_STATS_BLOB_VER;
    out->count = (s->count <= KOLEOS_STATS_DAYS) ? s->count : (uint8_t)KOLEOS_STATS_DAYS;
    for (uint8_t i = 0u; i < out->count; ++i) {
        out->days[i] = s->days[i];
    }
}

bool koleos_stats_import_blob(koleos_stats_t *s, const koleos_stats_blob_t *in)
{
    if (s == NULL || in == NULL) {
        return false;
    }
    if (in->magic != KOLEOS_STATS_BLOB_MAGIC ||
        in->version != KOLEOS_STATS_BLOB_VER ||
        in->count > KOLEOS_STATS_DAYS) {
        return false;
    }
    koleos_stats_init(s);
    s->count = in->count;
    for (uint8_t i = 0u; i < s->count; ++i) {
        s->days[i] = in->days[i];
    }
    s->dirty = false;
    s->sd_dirty = false;
    return true;
}

static bool day_has_activity(const koleos_day_stat_t *d)
{
    return d != NULL && (d->distance_m > 0u || d->drive_sec > 0u || d->trips > 0u);
}

static void merge_day_max(koleos_day_stat_t *dst, const koleos_day_stat_t *src)
{
    if (src->distance_m > dst->distance_m) {
        dst->distance_m = src->distance_m;
    }
    if (src->drive_sec > dst->drive_sec) {
        dst->drive_sec = src->drive_sec;
    }
    if (src->max_speed_x10 > dst->max_speed_x10) {
        dst->max_speed_x10 = src->max_speed_x10;
    }
    if (src->trips > dst->trips) {
        dst->trips = src->trips;
    }
}

static void sort_days_asc(koleos_day_stat_t *arr, size_t n)
{
    for (size_t i = 1; i < n; ++i) {
        koleos_day_stat_t key = arr[i];
        size_t j = i;
        while (j > 0 && arr[j - 1].ymd > key.ymd) {
            arr[j] = arr[j - 1];
            --j;
        }
        arr[j] = key;
    }
}

bool koleos_stats_has_data(const koleos_stats_t *s)
{
    if (s == NULL) {
        return false;
    }
    for (uint8_t i = 0u; i < s->count && i < KOLEOS_STATS_DAYS; ++i) {
        if (day_has_activity(&s->days[i])) {
            return true;
        }
    }
    return false;
}

bool koleos_stats_format_csv_row(const koleos_day_stat_t *d, char *out, size_t out_len)
{
    if (d == NULL || out == NULL || out_len < 32u) {
        return false;
    }
    unsigned long yr = 0u, mo = 0u, dy = 0u;
    if (d->ymd > 0u) {
        yr = (unsigned long)(d->ymd / 10000u);
        mo = (unsigned long)((d->ymd / 100u) % 100u);
        dy = (unsigned long)(d->ymd % 100u);
    }
    double km = (double)d->distance_m / 1000.0;
    double avg = (double)koleos_stats_avg_kmh(d);
    double mx = (double)d->max_speed_x10 / 10.0;
    int n = snprintf(out, out_len, "%04lu-%02lu-%02lu,%.3f,%lu,%.1f,%.1f,%u\n",
                     yr, mo, dy, km, (unsigned long)d->drive_sec, avg, mx, (unsigned)d->trips);
    return (n > 0 && (size_t)n < out_len);
}

bool koleos_stats_parse_csv_row(const char *line, koleos_day_stat_t *out)
{
    if (line == NULL || out == NULL) {
        return false;
    }
    while (*line == ' ' || *line == '\t') {
        ++line;
    }
    if (*line == '\0' || *line == '\r' || *line == '\n' || *line == '#') {
        return false;
    }
    for (size_t i = 0; i < 4; ++i) {
        if (!isdigit((unsigned char)line[i])) {
            return false;
        }
    }
    if (line[4] != '-' || !isdigit((unsigned char)line[5]) || !isdigit((unsigned char)line[6]) ||
        line[7] != '-' || !isdigit((unsigned char)line[8]) || !isdigit((unsigned char)line[9]) ||
        line[10] != ',') {
        return false;
    }
    unsigned long yr = (unsigned long)((line[0] - '0') * 1000 + (line[1] - '0') * 100 +
                                       (line[2] - '0') * 10 + (line[3] - '0'));
    unsigned long mo = (unsigned long)((line[5] - '0') * 10 + (line[6] - '0'));
    unsigned long dy = (unsigned long)((line[8] - '0') * 10 + (line[9] - '0'));
    uint32_t ymd = 0u;
    if (yr == 0u && mo == 0u && dy == 0u) {
        ymd = 0u;
    } else if (yr >= 1970u && yr <= 2100u && mo >= 1u && mo <= 12u && dy >= 1u && dy <= 31u) {
        ymd = (uint32_t)(yr * 10000ul + mo * 100ul + dy);
    } else {
        return false;
    }

    const char *p = line + 11;
    char *end = NULL;

    errno = 0;
    double dist_km = strtod(p, &end);
    if (errno != 0 || end == p || *end != ',' || !isfinite(dist_km) ||
        dist_km < 0.0 || dist_km > 4000000.0) {
        return false;
    }
    p = end + 1;

    errno = 0;
    unsigned long drive_sec = strtoul(p, &end, 10);
    if (errno != 0 || end == p || *end != ',' || drive_sec > 86400000ul) {
        return false;
    }
    p = end + 1;

    errno = 0;
    double avg_kmh = strtod(p, &end);
    if (errno != 0 || end == p || *end != ',' || !isfinite(avg_kmh) || avg_kmh < 0.0) {
        return false;
    }
    p = end + 1;

    errno = 0;
    double max_kmh = strtod(p, &end);
    if (errno != 0 || end == p || *end != ',' || !isfinite(max_kmh) ||
        max_kmh < 0.0 || max_kmh > 500.0) {
        return false;
    }
    p = end + 1;

    errno = 0;
    unsigned long trips = strtoul(p, &end, 10);
    if (errno != 0 || end == p || trips > 65535ul) {
        return false;
    }
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') {
        ++end;
    }
    if (*end != '\0') {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->ymd = ymd;
    out->distance_m = (uint32_t)llround(dist_km * 1000.0);
    out->drive_sec = (uint32_t)drive_sec;
    out->max_speed_x10 = (uint16_t)llround(max_kmh * 10.0);
    out->trips = (uint16_t)trips;
    return true;
}

static bool write_csv_row(FILE *out_csv, const koleos_day_stat_t *d, size_t *out_rows)
{
    char row_buf[96];
    if (!koleos_stats_format_csv_row(d, row_buf, sizeof(row_buf))) {
        return false;
    }
    if (fputs(row_buf, out_csv) == EOF) {
        return false;
    }
    if (out_rows != NULL) {
        (*out_rows)++;
    }
    return true;
}

bool koleos_stats_merge_csv_stream(const koleos_stats_t *s, uint32_t reset_ymd, bool has_reset,
                                   FILE *in_csv, FILE *out_csv, size_t *out_rows)
{
    if (out_rows != NULL) {
        *out_rows = 0u;
    }
    if (s == NULL || out_csv == NULL) {
        return false;
    }
    if (fputs(KOLEOS_STATS_CSV_HEADER, out_csv) == EOF) {
        return false;
    }

    koleos_day_stat_t local[KOLEOS_STATS_DAYS];
    bool handled[KOLEOS_STATS_DAYS];
    size_t n_local = 0u;
    uint8_t n_in = (s->count <= KOLEOS_STATS_DAYS) ? s->count : (uint8_t)KOLEOS_STATS_DAYS;
    for (uint8_t i = 0u; i < n_in; ++i) {
        const koleos_day_stat_t *d = &s->days[i];
        bool dup = false;
        for (size_t j = 0u; j < n_local; ++j) {
            if (local[j].ymd == d->ymd) {
                merge_day_max(&local[j], d);
                dup = true;
                break;
            }
        }
        if (!dup && n_local < KOLEOS_STATS_DAYS) {
            local[n_local] = *d;
            handled[n_local] = false;
            n_local++;
        }
    }
    sort_days_asc(local, n_local);

    if (in_csv != NULL) {
        char line[160];
        koleos_day_stat_t row;
        while (fgets(line, sizeof(line), in_csv) != NULL) {
            if (!koleos_stats_parse_csv_row(line, &row)) {
                continue;
            }
            for (size_t i = 0u; i < n_local; ++i) {
                if (!handled[i] && local[i].ymd < row.ymd) {
                    handled[i] = true;
                    if (day_has_activity(&local[i])) {
                        if (!write_csv_row(out_csv, &local[i], out_rows)) {
                            return false;
                        }
                    }
                }
            }
            bool matched = false;
            for (size_t i = 0u; i < n_local; ++i) {
                if (!handled[i] && local[i].ymd == row.ymd) {
                    handled[i] = true;
                    matched = true;
                    if (has_reset && row.ymd == reset_ymd) {
                        row = local[i];
                    } else {
                        merge_day_max(&row, &local[i]);
                    }
                    break;
                }
            }
            if (!matched && has_reset && row.ymd == reset_ymd) {
                continue;
            }
            if (day_has_activity(&row)) {
                if (!write_csv_row(out_csv, &row, out_rows)) {
                    return false;
                }
            }
        }
    }

    for (size_t i = 0u; i < n_local; ++i) {
        if (!handled[i] && day_has_activity(&local[i])) {
            if (!write_csv_row(out_csv, &local[i], out_rows)) {
                return false;
            }
        }
    }
    return !ferror(out_csv);
}

bool koleos_stats_import_csv_stream(koleos_stats_t *s, FILE *in_csv, bool *out_changed)
{
    if (out_changed != NULL) {
        *out_changed = false;
    }
    if (s == NULL || in_csv == NULL) {
        return false;
    }

    koleos_day_stat_t top[KOLEOS_STATS_DAYS];
    size_t n_top = 0u;
    char line[160];
    koleos_day_stat_t row;
    bool saw_row = false;

    while (fgets(line, sizeof(line), in_csv) != NULL) {
        if (!koleos_stats_parse_csv_row(line, &row)) {
            continue;
        }
        if (!day_has_activity(&row)) {
            continue;
        }
        saw_row = true;
        bool updated = false;
        for (size_t i = 0u; i < n_top; ++i) {
            if (top[i].ymd == row.ymd) {
                merge_day_max(&top[i], &row);
                updated = true;
                break;
            }
        }
        if (updated) {
            continue;
        }
        if (n_top < KOLEOS_STATS_DAYS) {
            top[n_top++] = row;
            sort_days_asc(top, n_top);
        } else if (row.ymd > top[0].ymd) {
            top[0] = row;
            sort_days_asc(top, n_top);
        }
    }

    if (!saw_row) {
        return false;
    }

    koleos_day_stat_t combined[KOLEOS_STATS_DAYS * 2u];
    size_t n_comb = 0u;
    uint8_t n_cur = (s->count <= KOLEOS_STATS_DAYS) ? s->count : (uint8_t)KOLEOS_STATS_DAYS;
    for (uint8_t i = 0u; i < n_cur; ++i) {
        combined[n_comb++] = s->days[i];
    }

    bool changed = false;
    bool sd_behind = false;
    for (uint8_t j = 0u; j < n_cur; ++j) {
        if (!day_has_activity(&s->days[j])) {
            continue;
        }
        bool in_sd = false;
        for (size_t i = 0u; i < n_top; ++i) {
            if (top[i].ymd == s->days[j].ymd) {
                in_sd = true;
                if (s->days[j].distance_m > top[i].distance_m ||
                    s->days[j].drive_sec > top[i].drive_sec ||
                    s->days[j].max_speed_x10 > top[i].max_speed_x10 ||
                    s->days[j].trips > top[i].trips) {
                    sd_behind = true;
                }
                break;
            }
        }
        if (!in_sd) {
            sd_behind = true;
        }
    }
    for (size_t i = 0u; i < n_top; ++i) {
        bool found = false;
        for (size_t j = 0u; j < n_comb; ++j) {
            if (combined[j].ymd == top[i].ymd) {
                koleos_day_stat_t before = combined[j];
                merge_day_max(&combined[j], &top[i]);
                if (memcmp(&before, &combined[j], sizeof(before)) != 0) {
                    changed = true;
                }
                found = true;
                break;
            }
        }
        if (!found && n_comb < KOLEOS_STATS_DAYS * 2u) {
            combined[n_comb++] = top[i];
            changed = true;
        }
    }
    sort_days_asc(combined, n_comb);

    size_t start = (n_comb > KOLEOS_STATS_DAYS) ? (n_comb - KOLEOS_STATS_DAYS) : 0u;
    size_t keep = n_comb - start;
    if (keep != (size_t)s->count ||
        (keep > 0u && memcmp(s->days, &combined[start], keep * sizeof(s->days[0])) != 0)) {
        changed = true;
    }
    s->count = (uint8_t)keep;
    memset(s->days, 0, sizeof(s->days));
    for (size_t i = 0u; i < keep; ++i) {
        s->days[i] = combined[start + i];
    }
    if (changed) {
        s->dirty = true;
    }
    if (sd_behind) {
        s->sd_dirty = true;
    }
    if (out_changed != NULL) {
        *out_changed = changed;
    }
    return true;
}
