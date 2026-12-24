#include "koleos_traffic_logic.h"

#include <ctype.h>
#include <string.h>

static bool ascii_ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool parse_uint_prefix(const char *s, size_t len, uint32_t *out)
{
    size_t i = 0;
    uint32_t val = 0;
    bool got = false;
    while (i < len && isspace((unsigned char)s[i])) {
        i++;
    }
    while (i < len && isdigit((unsigned char)s[i])) {
        got = true;
        if (val < 100000u) {
            val = val * 10u + (uint32_t)(s[i] - '0');
        }
        i++;
    }
    if (!got) {
        return false;
    }
    if (val > KOLEOS_TL_MAX_COUNTDOWN_S) {
        val = KOLEOS_TL_MAX_COUNTDOWN_S;
    }
    *out = val;
    return true;
}

static const char *find_json_key(const char *buf, size_t len, const char *key)
{
    size_t klen = strlen(key);
    if (len < klen + 2u) {
        return NULL;
    }
    for (size_t i = 0; i + klen + 2u <= len; ++i) {
        if (buf[i] == '"' && ascii_ieq_n(&buf[i + 1], key, klen) && buf[i + 1 + klen] == '"') {
            const char *p = &buf[i + 2 + klen];
            size_t rem = len - (size_t)(p - buf);
            while (rem > 0 && isspace((unsigned char)*p)) {
                p++;
                rem--;
            }
            if (rem > 0 && *p == ':') {
                p++;
                rem--;
                while (rem > 0 && isspace((unsigned char)*p)) {
                    p++;
                    rem--;
                }
                return p;
            }
        }
    }
    return NULL;
}

static bool parse_light_token(const char *tok, size_t len, koleos_tl_light_t *out)
{
    if (len == 0) {
        return false;
    }
    if ((len == 1 && (tok[0] == 'r' || tok[0] == 'R')) ||
        (len == 3 && ascii_ieq_n(tok, "red", 3))) {
        *out = KOLEOS_TL_LIGHT_RED;
        return true;
    }
    if ((len == 1 && (tok[0] == 'g' || tok[0] == 'G')) ||
        (len == 5 && ascii_ieq_n(tok, "green", 5)) ||
        (len == 2 && ascii_ieq_n(tok, "go", 2))) {
        *out = KOLEOS_TL_LIGHT_GREEN;
        return true;
    }
    if ((len == 1 && (tok[0] == 'y' || tok[0] == 'Y')) ||
        (len == 6 && ascii_ieq_n(tok, "yellow", 6)) ||
        (len == 5 && ascii_ieq_n(tok, "amber", 5))) {
        *out = KOLEOS_TL_LIGHT_YELLOW;
        return true;
    }
    if ((len == 1 && (tok[0] == 'c' || tok[0] == 'C' || tok[0] == '0' || tok[0] == 'n' || tok[0] == 'N')) ||
        (len == 4 && ascii_ieq_n(tok, "none", 4)) ||
        (len == 5 && ascii_ieq_n(tok, "clear", 5)) ||
        (len == 3 && ascii_ieq_n(tok, "off", 3))) {
        *out = KOLEOS_TL_LIGHT_NONE;
        return true;
    }
    return false;
}

void koleos_tl_init(koleos_tl_state_t *st)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->phase = KOLEOS_TL_PHASE_NONE;
}

void koleos_tl_clear(koleos_tl_state_t *st)
{
    koleos_tl_init(st);
}

bool koleos_tl_parse_packet(const uint8_t *data, size_t len, koleos_tl_packet_t *out)
{
    char buf[128];
    size_t start = 0;
    size_t end;

    if (data == NULL || out == NULL || len == 0) {
        return false;
    }
    if (len >= sizeof(buf)) {
        len = sizeof(buf) - 1u;
    }
    memcpy(buf, data, len);
    buf[len] = '\0';

    while (start < len && isspace((unsigned char)buf[start])) {
        start++;
    }
    end = len;
    while (end > start && isspace((unsigned char)buf[end - 1u])) {
        end--;
    }
    if (start >= end) {
        return false;
    }

    const char *s = &buf[start];
    size_t slen = end - start;
    memset(out, 0, sizeof(*out));

    /* Format 1: JSON e.g. {"state":"red","countdown":5} or {"s":"R","t":5} */
    if (s[0] == '{') {
        const char *st_val = find_json_key(s, slen, "state");
        if (st_val == NULL) {
            st_val = find_json_key(s, slen, "s");
        }
        if (st_val == NULL) {
            st_val = find_json_key(s, slen, "light");
        }
        if (st_val == NULL) {
            return false;
        }
        size_t rem = slen - (size_t)(st_val - s);
        if (rem >= 2 && *st_val == '"') {
            st_val++;
            rem--;
            size_t tlen = 0;
            while (tlen < rem && st_val[tlen] != '"') {
                tlen++;
            }
            if (!parse_light_token(st_val, tlen, &out->light)) {
                return false;
            }
        } else {
            return false;
        }

        const char *cd_val = find_json_key(s, slen, "countdown");
        if (cd_val == NULL) {
            cd_val = find_json_key(s, slen, "t");
        }
        if (cd_val == NULL) {
            cd_val = find_json_key(s, slen, "sec");
        }
        if (cd_val != NULL) {
            uint32_t sec = 0;
            size_t cd_rem = slen - (size_t)(cd_val - s);
            if (parse_uint_prefix(cd_val, cd_rem, &sec)) {
                out->countdown_s = (uint16_t)sec;
                out->has_countdown = true;
            }
        }
        return true;
    }

    /* Format 2: Compact text e.g. "R:5", "RED:12", "R 5", "R5", "G", "C" */
    size_t tok_len = 0;
    while (tok_len < slen && isalpha((unsigned char)s[tok_len])) {
        tok_len++;
    }
    if (tok_len == 0) {
        if (slen == 1 && s[0] == '0') {
            out->light = KOLEOS_TL_LIGHT_NONE;
            return true;
        }
        return false;
    }
    /* Support single-letter shorthand directly followed by digits like "R5" */
    if (tok_len > 0 && !parse_light_token(s, tok_len, &out->light)) {
        return false;
    }
    size_t pos = tok_len;
    while (pos < slen && (isspace((unsigned char)s[pos]) || s[pos] == ':' || s[pos] == ',' || s[pos] == '=')) {
        pos++;
    }
    if (pos < slen) {
        uint32_t sec = 0;
        if (!parse_uint_prefix(&s[pos], slen - pos, &sec)) {
            return false;
        }
        out->countdown_s = (uint16_t)sec;
        out->has_countdown = true;
    }
    return true;
}

void koleos_tl_apply_packet(koleos_tl_state_t *st, const koleos_tl_packet_t *pkt, uint32_t now_ms)
{
    if (st == NULL || pkt == NULL) {
        return;
    }

    switch (pkt->light) {
    case KOLEOS_TL_LIGHT_RED: {
        uint32_t cd_ms = pkt->has_countdown ? ((uint32_t)pkt->countdown_s * 1000u) : 0u;
        st->rx_seen = true;
        st->last_rx_ms = now_ms;
        st->countdown_end_ms = now_ms + cd_ms;
        if (cd_ms <= KOLEOS_TL_PREEMPT_THRESHOLD_MS) {
            if (st->phase != KOLEOS_TL_PHASE_PREEMPT_RED) {
                st->preempt_start_ms = now_ms;
            }
            st->phase = KOLEOS_TL_PHASE_PREEMPT_RED;
        } else {
            st->phase = KOLEOS_TL_PHASE_WAIT;
        }
        break;
    }
    case KOLEOS_TL_LIGHT_GREEN:
        /* Only hold the preemptive GO screen for 1s when transitioning out of
         * a red countdown; ignore steady green updates while cruising. */
        if (st->phase == KOLEOS_TL_PHASE_WAIT || st->phase == KOLEOS_TL_PHASE_PREEMPT_RED) {
            st->phase = KOLEOS_TL_PHASE_PREEMPT_GREEN;
            st->green_start_ms = now_ms;
            st->last_rx_ms = now_ms;
            st->rx_seen = true;
        }
        break;
    case KOLEOS_TL_LIGHT_YELLOW:
    case KOLEOS_TL_LIGHT_NONE:
    default:
        koleos_tl_clear(st);
        break;
    }
}

void koleos_tl_on_disconnect(koleos_tl_state_t *st)
{
    if (st == NULL) {
        return;
    }
    /* Do not leave a red flashing screen stuck after Bluetooth disconnects;
     * let an already-active 1s GREEN hold finish naturally. */
    if (st->phase != KOLEOS_TL_PHASE_PREEMPT_GREEN) {
        koleos_tl_clear(st);
    }
}

void koleos_tl_tick(koleos_tl_state_t *st, uint32_t now_ms, bool suppress,
                    bool ble_connected, koleos_tl_view_t *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        out->ble_connected = ble_connected;
        out->suppressed = suppress;
    }
    if (st == NULL) {
        return;
    }

    if (st->phase == KOLEOS_TL_PHASE_WAIT || st->phase == KOLEOS_TL_PHASE_PREEMPT_RED) {
        if (st->rx_seen && (uint32_t)(now_ms - st->last_rx_ms) >= KOLEOS_TL_STALE_TIMEOUT_MS) {
            koleos_tl_clear(st);
        } else {
            int32_t diff = (int32_t)(st->countdown_end_ms - now_ms);
            if (diff > 0) {
                uint32_t rem_ms = (uint32_t)diff;
                if (rem_ms <= KOLEOS_TL_PREEMPT_THRESHOLD_MS) {
                    if (st->phase != KOLEOS_TL_PHASE_PREEMPT_RED) {
                        st->phase = KOLEOS_TL_PHASE_PREEMPT_RED;
                        st->preempt_start_ms = now_ms;
                    }
                } else {
                    st->phase = KOLEOS_TL_PHASE_WAIT;
                }
                if (out != NULL) {
                    out->remaining_ms = rem_ms;
                    out->remaining_sec = (uint16_t)((rem_ms + 999u) / 1000u);
                }
            } else {
                uint32_t over_ms = (uint32_t)(now_ms - st->countdown_end_ms);
                if (over_ms >= KOLEOS_TL_ZERO_GRACE_MS) {
                    /* Phone did not send GREEN within grace window after 0s;
                     * safely release preemption so the gauge never locks up. */
                    koleos_tl_clear(st);
                } else {
                    if (st->phase != KOLEOS_TL_PHASE_PREEMPT_RED) {
                        st->phase = KOLEOS_TL_PHASE_PREEMPT_RED;
                        st->preempt_start_ms = now_ms;
                    }
                    if (out != NULL) {
                        out->remaining_ms = 0u;
                        out->remaining_sec = 0u;
                    }
                }
            }
        }
    } else if (st->phase == KOLEOS_TL_PHASE_PREEMPT_GREEN) {
        uint32_t elapsed = (uint32_t)(now_ms - st->green_start_ms);
        if (elapsed >= KOLEOS_TL_GREEN_HOLD_MS) {
            koleos_tl_clear(st);
        } else if (out != NULL) {
            out->green_hold_left_ms = KOLEOS_TL_GREEN_HOLD_MS - elapsed;
        }
    }

    if (out != NULL) {
        out->phase = st->phase;
        out->preempt = !suppress &&
                       (st->phase == KOLEOS_TL_PHASE_PREEMPT_RED ||
                        st->phase == KOLEOS_TL_PHASE_PREEMPT_GREEN);
        if (out->preempt && st->phase == KOLEOS_TL_PHASE_PREEMPT_RED) {
            uint32_t dt = (uint32_t)(now_ms - st->preempt_start_ms);
            out->flash_on = ((dt / KOLEOS_TL_FLASH_HALF_MS) % 2u) == 0u;
        } else if (out->preempt && st->phase == KOLEOS_TL_PHASE_PREEMPT_GREEN) {
            out->flash_on = true;
        }
    }
}

const char *koleos_tl_phase_label(koleos_tl_phase_t phase)
{
    switch (phase) {
    case KOLEOS_TL_PHASE_WAIT:
        return "WAIT";
    case KOLEOS_TL_PHASE_PREEMPT_RED:
        return "PREEMPT_RED";
    case KOLEOS_TL_PHASE_PREEMPT_GREEN:
        return "PREEMPT_GREEN";
    case KOLEOS_TL_PHASE_NONE:
    default:
        return "NONE";
    }
}
