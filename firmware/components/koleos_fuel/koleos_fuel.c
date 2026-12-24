#include "koleos_fuel.h"

#include <math.h>
#include <string.h>

void koleos_fuel_init_ex(koleos_fuel_filter_t *f, float tank_l, uint32_t window_ms,
                         uint32_t stale_ms, float low_pct, float crit_pct)
{
    memset(f, 0, sizeof(*f));
    f->tank_capacity_l = (tank_l > 1.0f) ? tank_l : KOLEOS_TANK_CAPACITY_L;
    f->window_ms = (window_ms >= 2000u && window_ms <= 5000u) ? window_ms : KOLEOS_FUEL_MA_WINDOW_MS;
    f->stale_ms = stale_ms ? stale_ms : KOLEOS_FUEL_STALE_MS;
    f->low_pct = low_pct;
    f->crit_pct = crit_pct;
    f->level = KOLEOS_FUEL_MISSING;
}

void koleos_fuel_init(koleos_fuel_filter_t *f)
{
    koleos_fuel_init_ex(f, KOLEOS_TANK_CAPACITY_L, KOLEOS_FUEL_MA_WINDOW_MS,
                        KOLEOS_FUEL_STALE_MS, KOLEOS_FUEL_LOW_PCT, KOLEOS_FUEL_CRIT_PCT);
}

void koleos_fuel_reset(koleos_fuel_filter_t *f)
{
    float tank = f->tank_capacity_l;
    uint32_t window = f->window_ms;
    uint32_t stale = f->stale_ms;
    float low = f->low_pct;
    float crit = f->crit_pct;
    koleos_fuel_init_ex(f, tank, window, stale, low, crit);
}

float koleos_fuel_percent(float liters, float tank_l)
{
    if (tank_l <= 0.0f) {
        return 0.0f;
    }
    float pct = (liters / tank_l) * 100.0f;
    if (pct < 0.0f) {
        return 0.0f;
    }
    if (pct > 100.0f) {
        return 100.0f;
    }
    return pct;
}

float koleos_fuel_range_km(float liters, float consumption_l_per_100km)
{
    if (!isfinite(liters) || !isfinite(consumption_l_per_100km) ||
        liters < 0.0f || consumption_l_per_100km < 0.5f) {
        return -1.0f;
    }
    return (liters / consumption_l_per_100km) * 100.0f;
}

static void drop_old(koleos_fuel_filter_t *f, uint32_t now_ms)
{
    while (f->count > 0) {
        uint8_t idx = (uint8_t)((f->head + KOLEOS_FUEL_MAX_SAMPLES - f->count) % KOLEOS_FUEL_MAX_SAMPLES);
        uint32_t age = now_ms - f->samples[idx].t_ms;
        if (age <= f->window_ms) {
            break;
        }
        f->count--;
    }
}

static float average(const koleos_fuel_filter_t *f)
{
    if (f->count == 0) {
        return 0.0f;
    }
    float sum = 0.0f;
    for (uint8_t i = 0; i < f->count; ++i) {
        uint8_t idx = (uint8_t)((f->head + KOLEOS_FUEL_MAX_SAMPLES - f->count + i) % KOLEOS_FUEL_MAX_SAMPLES);
        sum += f->samples[idx].liters;
    }
    return sum / (float)f->count;
}

static void classify(koleos_fuel_filter_t *f)
{
    if (!f->display_valid) {
        f->level = KOLEOS_FUEL_MISSING;
        f->numeric_locked = false;
        return;
    }
    f->display_pct = koleos_fuel_percent(f->display_l, f->tank_capacity_l);
    if (f->display_pct < f->crit_pct) {
        f->level = KOLEOS_FUEL_CRITICAL;
        if (!f->numeric_locked) {
            f->numeric_locked = true;
            f->locked_l = f->display_l;
            f->locked_pct = f->display_pct;
        }
    } else if (f->display_pct < f->low_pct) {
        f->level = KOLEOS_FUEL_LOW;
        f->numeric_locked = false;
    } else {
        f->level = KOLEOS_FUEL_OK;
        f->numeric_locked = false;
    }
}

void koleos_fuel_push(koleos_fuel_filter_t *f, uint32_t now_ms, bool raw_valid, float liters)
{
    if (!raw_valid) {
        koleos_fuel_tick(f, now_ms);
        return;
    }
    if (!isfinite(liters) || liters < 0.0f) {
        koleos_fuel_tick(f, now_ms);
        return;
    }

    f->samples[f->head].liters = liters;
    f->samples[f->head].t_ms = now_ms;
    f->head = (uint8_t)((f->head + 1u) % KOLEOS_FUEL_MAX_SAMPLES);
    if (f->count < KOLEOS_FUEL_MAX_SAMPLES) {
        f->count++;
    }
    f->have_sample = true;
    f->last_valid_ms = now_ms;
    drop_old(f, now_ms);
    f->display_l = average(f);
    f->display_valid = true;
    classify(f);
}

void koleos_fuel_tick(koleos_fuel_filter_t *f, uint32_t now_ms)
{
    drop_old(f, now_ms);
    if (!f->have_sample || (now_ms - f->last_valid_ms) > f->stale_ms) {
        f->display_valid = false;
        f->level = KOLEOS_FUEL_MISSING;
        f->numeric_locked = false;
        return;
    }
    if (f->count > 0) {
        f->display_l = average(f);
        f->display_valid = true;
        classify(f);
    }
}

void koleos_fuel_view(const koleos_fuel_filter_t *f, koleos_fuel_view_t *view)
{
    memset(view, 0, sizeof(*view));
    view->level = f->level;
    if (!f->display_valid || f->level == KOLEOS_FUEL_MISSING) {
        view->show_dashes = true;
        view->show_numeric = false;
        return;
    }
    view->show_numeric = true;
    view->show_dashes = false;
    if (f->numeric_locked) {
        view->liters = f->locked_l;
        view->percent = f->locked_pct;
    } else {
        view->liters = f->display_l;
        view->percent = f->display_pct;
    }
    view->amber = (f->level == KOLEOS_FUEL_LOW);
    view->red = (f->level == KOLEOS_FUEL_CRITICAL);
}
