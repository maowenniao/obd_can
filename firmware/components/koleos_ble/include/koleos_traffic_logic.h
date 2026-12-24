#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_TL_PREEMPT_THRESHOLD_MS  5000u
#define KOLEOS_TL_GREEN_HOLD_MS         1000u
#define KOLEOS_TL_ZERO_GRACE_MS         2000u
#define KOLEOS_TL_STALE_TIMEOUT_MS      8000u
#define KOLEOS_TL_FLASH_HALF_MS         200u
#define KOLEOS_TL_MAX_COUNTDOWN_S       300u

typedef enum {
    KOLEOS_TL_LIGHT_NONE = 0,
    KOLEOS_TL_LIGHT_RED,
    KOLEOS_TL_LIGHT_YELLOW,
    KOLEOS_TL_LIGHT_GREEN,
} koleos_tl_light_t;

typedef enum {
    KOLEOS_TL_PHASE_NONE = 0,
    KOLEOS_TL_PHASE_WAIT,           /* Red countdown > 5s (non-preemptive) */
    KOLEOS_TL_PHASE_PREEMPT_RED,    /* Red countdown <= 5s (full-screen red flash) */
    KOLEOS_TL_PHASE_PREEMPT_GREEN,  /* Green light just turned on (1s GO hold) */
} koleos_tl_phase_t;

typedef struct {
    koleos_tl_light_t light;
    uint16_t countdown_s;
    bool has_countdown;
} koleos_tl_packet_t;

typedef struct {
    koleos_tl_phase_t phase;
    uint32_t last_rx_ms;
    uint32_t countdown_end_ms;
    uint32_t green_start_ms;
    uint32_t preempt_start_ms;
    bool rx_seen;
} koleos_tl_state_t;

typedef struct {
    koleos_tl_phase_t phase;
    bool preempt;
    bool flash_on;
    bool suppressed;
    bool ble_connected;
    uint16_t remaining_sec;
    uint32_t remaining_ms;
    uint32_t green_hold_left_ms;
} koleos_tl_view_t;

void koleos_tl_init(koleos_tl_state_t *st);
void koleos_tl_clear(koleos_tl_state_t *st);

/* Parses compact ASCII ("R:5", "RED:12", "G", "Y:3", "C") or simple JSON
 * ({"state":"red","countdown":5} / {"s":"R","t":5}). Returns false on invalid input. */
bool koleos_tl_parse_packet(const uint8_t *data, size_t len, koleos_tl_packet_t *out);

void koleos_tl_apply_packet(koleos_tl_state_t *st, const koleos_tl_packet_t *pkt, uint32_t now_ms);
void koleos_tl_on_disconnect(koleos_tl_state_t *st);
void koleos_tl_tick(koleos_tl_state_t *st, uint32_t now_ms, bool suppress,
                    bool ble_connected, koleos_tl_view_t *out);
const char *koleos_tl_phase_label(koleos_tl_phase_t phase);

#ifdef __cplusplus
}
#endif
