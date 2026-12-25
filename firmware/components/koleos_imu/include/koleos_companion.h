#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_BOOT_DURATION_MS   3000u
#define KOLEOS_BOOT_PSRAM_MAX     (3500u * 1024u) /* 3.5 MB cap inside 8 MB PSRAM */
#define KOLEOS_BOOT_MIN_DIM       64u
#define KOLEOS_BOOT_MAX_DIM       466u
#define KOLEOS_BOOT_MIN_FPS       5u
#define KOLEOS_BOOT_MAX_FPS       30u
#define KOLEOS_BOOT_MAX_FRAMES    90u
#define KOLEOS_KBA_HEADER_BYTES   12u

typedef struct {
    bool active;
    float progress;       /* 0.0 .. 1.0 */
    uint8_t ring_pct;     /* 0 .. 100 */
    uint8_t scale_pct;    /* 68 .. 100 */
    float glint_pos;      /* -1.0 .. +1.0 */
    uint8_t text_opa;     /* 0 .. 255 */
    uint8_t overlay_opa;  /* 0 .. 255 */
} koleos_boot_state_t;

typedef struct {
    bool active;
    uint8_t bg_opa;       /* 0 .. 255 */
    uint8_t logo_opa;     /* 0 .. 255 */
    uint8_t scale_pct;    /* 86 .. 104 */
} koleos_shutdown_state_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t fps;
    uint16_t frame_count;
    uint32_t frame_bytes;
    uint32_t total_bytes;
} koleos_kba_header_t;

typedef enum {
    KOLEOS_FUN_BUDDY = 0,
    KOLEOS_FUN_HYDRO = 1,
} koleos_fun_mode_t;

typedef enum {
    KOLEOS_MOOD_CALM = 0,
    KOLEOS_MOOD_CRUISE = 1,
    KOLEOS_MOOD_SPORT = 2,
    KOLEOS_MOOD_BRAKE = 3,
    KOLEOS_MOOD_SLEEPY = 4,
    KOLEOS_MOOD_HAPPY = 5,
} koleos_mood_t;

typedef struct {
    float x;          /* normalized lateral offset [-1, 1] */
    float y;          /* normalized vertical offset [-1, 1] */
    float vx;
    float vy;
    float tilt_deg;   /* companion lean angle [-26, 26] */
    float slosh_deg;  /* liquid surface tilt [-38, 38] */
    float slosh_vel;
    float wave_phase; /* radians [0, 2*pi) */
    float idle_sec;   /* consecutive stationary seconds */
    float blink_sec;  /* periodic blink timer */
    float pet_sec;    /* remaining petted-happy reaction seconds */
    float hop_y;      /* vertical bounce spring displacement [-1, 1] */
    float hop_vel;    /* vertical bounce spring velocity */
    float look_x;     /* smoothed eye gaze X [-1, 1] */
    float look_y;     /* smoothed eye gaze Y [-1, 1] */
    uint32_t pet_count;
    bool blinking;
    koleos_mood_t mood;
} koleos_companion_t;

void koleos_boot_eval(uint32_t elapsed_ms, koleos_boot_state_t *out);
void koleos_shutdown_eval(uint8_t fade_pct, bool sleep_state, koleos_shutdown_state_t *out);
bool koleos_kba_validate_header(const uint8_t *buf, size_t len, uint32_t max_bytes,
                                koleos_kba_header_t *out);
void koleos_companion_init(koleos_companion_t *c);
void koleos_companion_pet(koleos_companion_t *c);
void koleos_companion_splash(koleos_companion_t *c);
void koleos_companion_step(koleos_companion_t *c, float dt_s, float lat_g, float lon_g,
                           float speed_kmh, bool valid);
const char *koleos_mood_label(koleos_mood_t mood);

#ifdef __cplusplus
}
#endif
