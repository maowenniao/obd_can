#include "koleos_stats.h"

#include <math.h>
#include <stddef.h>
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
        }

        uint16_t spd_x10 = (uint16_t)lroundf(spd * 10.0f);
        if (spd_x10 > today->max_speed_x10) {
            today->max_speed_x10 = spd_x10;
            s->dirty = true;
        }

        if (!s->trip_active && spd >= 3.0f) {
            s->trip_active = true;
            today->trips++;
            s->dirty = true;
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
    return true;
}
