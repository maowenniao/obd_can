#include "koleos_companion.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf(float v, float lo, float hi)
{
    if (!isfinite(v)) {
        return 0.0f;
    }
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

void koleos_boot_eval(uint32_t elapsed_ms, koleos_boot_state_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (elapsed_ms >= KOLEOS_BOOT_DURATION_MS) {
        out->active = false;
        out->progress = 1.0f;
        out->ring_pct = 100u;
        out->scale_pct = 100u;
        out->glint_pos = 1.0f;
        out->text_opa = 255u;
        out->overlay_opa = 0u;
        return;
    }

    float t = (float)elapsed_ms / (float)KOLEOS_BOOT_DURATION_MS;
    out->active = true;
    out->progress = t;

    /* Outer ring charges smoothly from 0..750ms (cubic ease-out). */
    float rp = clampf((float)elapsed_ms / 750.0f, 0.0f, 1.0f);
    float re = 1.0f - (1.0f - rp) * (1.0f - rp) * (1.0f - rp);
    out->ring_pct = (uint8_t)lroundf(re * 100.0f);

    /* Nouvel'R emblem scales up smoothly from 68% -> 100% over 0..800ms. */
    float sp = clampf((float)elapsed_ms / 800.0f, 0.0f, 1.0f);
    float se = 1.0f - (1.0f - sp) * (1.0f - sp);
    out->scale_pct = (uint8_t)lroundf(68.0f + se * 32.0f);

    /* Specular diagonal glint sweeps across 750..1950ms. */
    float gp = clampf(((float)elapsed_ms - 750.0f) / 1200.0f, 0.0f, 1.0f);
    out->glint_pos = -1.0f + gp * 2.0f;

    /* Title text fades in over 700..1250ms. */
    float tp = clampf(((float)elapsed_ms - 700.0f) / 550.0f, 0.0f, 1.0f);
    out->text_opa = (uint8_t)lroundf(tp * 255.0f);

    /* Hold crisp emblem until 2350ms, then fade overlay gracefully to 3000ms. */
    if (elapsed_ms <= 2350u) {
        out->overlay_opa = 255u;
    } else {
        float fp = clampf(((float)elapsed_ms - 2350.0f) / 650.0f, 0.0f, 1.0f);
        float fe = fp * fp;
        out->overlay_opa = (uint8_t)lroundf((1.0f - fe) * 255.0f);
    }
}

void koleos_shutdown_eval(uint8_t fade_pct, bool sleep_state, koleos_shutdown_state_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->active = true;
    if (sleep_state) {
        out->bg_opa = 255u;
        out->logo_opa = 0u;
        out->scale_pct = 86u;
        return;
    }

    float p = clampf((100.0f - (float)fade_pct) / 100.0f, 0.0f, 1.0f);
    float bp = clampf(p / 0.22f, 0.0f, 1.0f);
    out->bg_opa = (uint8_t)lroundf(bp * 255.0f);

    if (p <= 0.22f) {
        float le = 1.0f - (1.0f - bp) * (1.0f - bp);
        out->logo_opa = (uint8_t)lroundf(le * 255.0f);
        out->scale_pct = (uint8_t)lroundf(104.0f - 4.0f * bp);
    } else if (p <= 0.42f) {
        out->logo_opa = 255u;
        out->scale_pct = 100u;
    } else {
        float fp = clampf((p - 0.42f) / 0.58f, 0.0f, 1.0f);
        float fe = fp * fp;
        out->logo_opa = (uint8_t)lroundf((1.0f - fe) * 255.0f);
        out->scale_pct = (uint8_t)lroundf(100.0f - 14.0f * fe);
    }
}

bool koleos_kba_validate_header(const uint8_t *buf, size_t len, uint32_t max_bytes,
                                koleos_kba_header_t *out)
{
    if (buf == NULL || len < KOLEOS_KBA_HEADER_BYTES || out == NULL) {
        return false;
    }
    if (memcmp(buf, "KBA1", 4) != 0) {
        return false;
    }
    uint16_t w = read_le16(buf + 4);
    uint16_t h = read_le16(buf + 6);
    uint16_t fps = read_le16(buf + 8);
    uint16_t count = read_le16(buf + 10);

    if (w < KOLEOS_BOOT_MIN_DIM || w > KOLEOS_BOOT_MAX_DIM ||
        h < KOLEOS_BOOT_MIN_DIM || h > KOLEOS_BOOT_MAX_DIM ||
        fps < KOLEOS_BOOT_MIN_FPS || fps > KOLEOS_BOOT_MAX_FPS ||
        count == 0u || count > KOLEOS_BOOT_MAX_FRAMES) {
        return false;
    }
    uint64_t frame_bytes = (uint64_t)w * (uint64_t)h * 2u; /* RGB565 */
    uint64_t total_bytes = frame_bytes * (uint64_t)count;
    if (total_bytes == 0u || total_bytes > (uint64_t)max_bytes) {
        return false;
    }
    out->width = w;
    out->height = h;
    out->fps = fps;
    out->frame_count = count;
    out->frame_bytes = (uint32_t)frame_bytes;
    out->total_bytes = (uint32_t)total_bytes;
    return true;
}

void koleos_companion_init(koleos_companion_t *c)
{
    if (c == NULL) {
        return;
    }
    memset(c, 0, sizeof(*c));
    c->mood = KOLEOS_MOOD_CALM;
}

void koleos_companion_pet(koleos_companion_t *c)
{
    if (c == NULL) {
        return;
    }
    c->pet_sec = 1.55f;
    c->idle_sec = 0.0f;
    c->hop_vel = -5.6f;
    c->pet_count++;
    c->mood = KOLEOS_MOOD_HAPPY;
}

void koleos_companion_splash(koleos_companion_t *c)
{
    if (c == NULL) {
        return;
    }
    float dir = (c->slosh_vel >= 0.0f) ? -1.0f : 1.0f;
    c->slosh_vel = clampf(c->slosh_vel + dir * 165.0f, -260.0f, 260.0f);
    c->idle_sec = 0.0f;
}

void koleos_companion_step(koleos_companion_t *c, float dt_s, float lat_g, float lon_g,
                           float speed_kmh, bool valid)
{
    if (c == NULL) {
        return;
    }
    float dt = clampf(dt_s, 0.005f, 0.12f);
    float lg = valid ? clampf(lat_g, -1.6f, 1.6f) : 0.0f;
    float ng = valid ? clampf(lon_g, -1.6f, 1.6f) : 0.0f;
    float spd = isfinite(speed_kmh) && speed_kmh > 0.0f ? speed_kmh : 0.0f;
    float total_g = sqrtf(lg * lg + ng * ng);

    /* Damped spring for companion / water ball center offset.
     * Hard cornering pushes mass opposite to turn; braking pitches forward (down). */
    float tx = clampf(-lg * 0.72f, -0.82f, 0.82f);
    float ty = clampf(-ng * 0.65f, -0.78f, 0.78f);
    const float k = 34.0f;
    const float damp = 7.4f;

    float ax = (tx - c->x) * k - c->vx * damp;
    float ay = (ty - c->y) * k - c->vy * damp;
    c->vx += ax * dt;
    c->vy += ay * dt;
    c->x += c->vx * dt;
    c->y += c->vy * dt;

    /* Clamp smoothly inside the circular glass bowl. */
    float r = sqrtf(c->x * c->x + c->y * c->y);
    if (r > 0.86f) {
        float inv = 0.86f / r;
        c->x *= inv;
        c->y *= inv;
        c->vx *= 0.4f;
        c->vy *= 0.4f;
    }

    float target_tilt = clampf(-lg * 24.0f, -26.0f, 26.0f);
    c->tilt_deg += (target_tilt - c->tilt_deg) * clampf(dt * 9.0f, 0.0f, 1.0f);

    /* Vertical bounce spring when petted or hitting high G. */
    float hop_acc = -c->hop_y * 92.0f - c->hop_vel * 9.0f;
    c->hop_vel += hop_acc * dt;
    c->hop_y = clampf(c->hop_y + c->hop_vel * dt, -1.0f, 1.0f);

    /* Smooth eye gaze tracking toward turns or gentle curiosity look-around at rest. */
    float tgt_lx = (total_g >= 0.08f) ? clampf(-lg * 1.15f, -1.0f, 1.0f)
                                      : (sinf(c->wave_phase * 0.45f) * 0.45f);
    float tgt_ly = (total_g >= 0.08f) ? clampf(-ng * 1.05f, -1.0f, 1.0f)
                                      : (cosf(c->wave_phase * 0.35f) * 0.22f);
    float gaze_alpha = clampf(dt * 11.0f, 0.0f, 1.0f);
    c->look_x += (tgt_lx - c->look_x) * gaze_alpha;
    c->look_y += (tgt_ly - c->look_y) * gaze_alpha;

    /* Under-damped liquid surface slosh physics. */
    float slosh_tgt = clampf(-lg * 30.0f - ng * 6.0f, -36.0f, 36.0f);
    const float sk = 28.0f;
    const float sd = 2.8f;
    float sa = (slosh_tgt - c->slosh_deg) * sk - c->slosh_vel * sd;
    c->slosh_vel += sa * dt;
    c->slosh_deg = clampf(c->slosh_deg + c->slosh_vel * dt, -38.0f, 38.0f);

    float wave_speed = 2.6f + total_g * 5.0f + (c->pet_sec > 0.0f ? 4.2f : 0.0f);
    c->wave_phase += wave_speed * dt;
    if (c->wave_phase >= (float)(2.0 * M_PI)) {
        c->wave_phase -= (float)(2.0 * M_PI);
    }

    if (c->pet_sec > 0.0f) {
        c->pet_sec = clampf(c->pet_sec - dt, 0.0f, 2.0f);
    }

    /* Idle/sleepy mood and gentle eye blink cycle. */
    if (spd < 1.5f && total_g < 0.12f && c->pet_sec <= 0.0f) {
        c->idle_sec = clampf(c->idle_sec + dt, 0.0f, 30.0f);
    } else {
        c->idle_sec = 0.0f;
    }

    c->blink_sec += dt;
    if (c->blink_sec >= 3.8f) {
        c->blink_sec -= 3.8f;
    }
    c->blinking = (c->blink_sec >= 3.60f);

    if (ng <= -0.38f) {
        c->mood = KOLEOS_MOOD_BRAKE;
    } else if (c->pet_sec > 0.0f) {
        c->mood = KOLEOS_MOOD_HAPPY;
    } else if (total_g >= 0.55f) {
        c->mood = KOLEOS_MOOD_SPORT;
    } else if (c->idle_sec >= 3.0f) {
        c->mood = KOLEOS_MOOD_SLEEPY;
    } else if (spd >= 15.0f) {
        c->mood = KOLEOS_MOOD_CRUISE;
    } else {
        c->mood = KOLEOS_MOOD_CALM;
    }
}

const char *koleos_mood_label(koleos_mood_t mood)
{
    switch (mood) {
    case KOLEOS_MOOD_CRUISE: return "CRUISE";
    case KOLEOS_MOOD_SPORT:  return "SPORT!";
    case KOLEOS_MOOD_BRAKE:  return "BRAKE!";
    case KOLEOS_MOOD_SLEEPY: return "SLEEPY";
    case KOLEOS_MOOD_HAPPY:  return "HAPPY!";
    case KOLEOS_MOOD_CALM:
    default:                 return "CALM";
    }
}
