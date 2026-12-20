#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Koleos II tank is typically listed at 60–65 L. This firmware uses 65.0 L. */
#define KOLEOS_TANK_CAPACITY_L     65.0f
#define KOLEOS_FUEL_MA_WINDOW_MS   3000u
#define KOLEOS_FUEL_STALE_MS       1000u
#define KOLEOS_FUEL_LOW_PCT        15.0f
#define KOLEOS_FUEL_CRIT_PCT        8.0f
#define KOLEOS_FUEL_MAX_SAMPLES    32

typedef enum {
    KOLEOS_FUEL_MISSING = 0,
    KOLEOS_FUEL_OK,
    KOLEOS_FUEL_LOW,
    KOLEOS_FUEL_CRITICAL
} koleos_fuel_level_t;

typedef struct {
    float liters;
    uint32_t t_ms;
} koleos_fuel_sample_t;

typedef struct {
    float tank_capacity_l;
    uint32_t window_ms;
    uint32_t stale_ms;
    float low_pct;
    float crit_pct;

    koleos_fuel_sample_t samples[KOLEOS_FUEL_MAX_SAMPLES];
    uint8_t count;
    uint8_t head;

    bool display_valid;
    float display_l;
    float display_pct;
    koleos_fuel_level_t level;
    bool numeric_locked;
    float locked_l;
    float locked_pct;

    uint32_t last_valid_ms;
    bool have_sample;
} koleos_fuel_filter_t;

typedef struct {
    bool show_numeric;
    bool show_dashes;
    float liters;
    float percent;
    koleos_fuel_level_t level;
    bool amber;
    bool red;
} koleos_fuel_view_t;

void koleos_fuel_init(koleos_fuel_filter_t *f);
void koleos_fuel_init_ex(koleos_fuel_filter_t *f, float tank_l, uint32_t window_ms,
                         uint32_t stale_ms, float low_pct, float crit_pct);
void koleos_fuel_reset(koleos_fuel_filter_t *f);

/* raw_valid=false means a missing or invalid 0x44E sample. */
void koleos_fuel_push(koleos_fuel_filter_t *f, uint32_t now_ms, bool raw_valid, float liters);
void koleos_fuel_tick(koleos_fuel_filter_t *f, uint32_t now_ms);
void koleos_fuel_view(const koleos_fuel_filter_t *f, koleos_fuel_view_t *view);

float koleos_fuel_percent(float liters, float tank_l);
float koleos_fuel_range_km(float liters, float consumption_l_per_100km);

#ifdef __cplusplus
}
#endif
