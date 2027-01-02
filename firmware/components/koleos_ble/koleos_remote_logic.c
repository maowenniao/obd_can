#include "koleos_remote_logic.h"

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

static bool ascii_ieq(const char *a, size_t alen, const char *lit)
{
    size_t llen = strlen(lit);
    return alen == llen && ascii_ieq_n(a, lit, llen);
}

static const char *find_json_key(const char *buf, size_t len, const char *key)
{
    size_t klen = strlen(key);
    if (len < klen + 2u) {
        return NULL;
    }
    for (size_t i = 0; i + klen + 2u <= len; ++i) {
        if (buf[i] == '"' && ascii_ieq_n(&buf[i + 1u], key, klen) && buf[i + 1u + klen] == '"') {
            const char *p = &buf[i + 2u + klen];
            size_t rem = len - (size_t)(p - buf);
            while (rem > 0u && isspace((unsigned char)*p)) {
                p++;
                rem--;
            }
            if (rem > 0u && *p == ':') {
                p++;
                rem--;
                while (rem > 0u && isspace((unsigned char)*p)) {
                    p++;
                    rem--;
                }
                return p;
            }
        }
    }
    return NULL;
}

static bool parse_page_token(const char *tok, size_t tlen, koleos_remote_action_t *out)
{
    if (tok == NULL || out == NULL || tlen == 0u) {
        return false;
    }
    if (ascii_ieq(tok, tlen, "next") || ascii_ieq(tok, tlen, "nxt") ||
        ascii_ieq(tok, tlen, "pg+") || ascii_ieq(tok, tlen, "page+") ||
        ascii_ieq(tok, tlen, "right")) {
        out->type = KOLEOS_REMOTE_ACT_NEXT_PAGE;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "prev") || ascii_ieq(tok, tlen, "prv") ||
        ascii_ieq(tok, tlen, "p") || ascii_ieq(tok, tlen, "pg-") ||
        ascii_ieq(tok, tlen, "page-") || ascii_ieq(tok, tlen, "left")) {
        out->type = KOLEOS_REMOTE_ACT_PREV_PAGE;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "home") || ascii_ieq(tok, tlen, "h")) {
        out->type = KOLEOS_REMOTE_ACT_HOME_P1;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "cw") || ascii_ieq(tok, tlen, "dial+") ||
        ascii_ieq(tok, tlen, "rot+")) {
        out->type = KOLEOS_REMOTE_ACT_DIAL_CW;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "ccw") || ascii_ieq(tok, tlen, "dial-") ||
        ascii_ieq(tok, tlen, "rot-")) {
        out->type = KOLEOS_REMOTE_ACT_DIAL_CCW;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "click") || ascii_ieq(tok, tlen, "ok") ||
        ascii_ieq(tok, tlen, "enter") || ascii_ieq(tok, tlen, "press")) {
        out->type = KOLEOS_REMOTE_ACT_CLICK;
        out->page_idx = 0u;
        return true;
    }
    if (ascii_ieq(tok, tlen, "long") || ascii_ieq(tok, tlen, "back") ||
        ascii_ieq(tok, tlen, "hold")) {
        out->type = KOLEOS_REMOTE_ACT_LONG_PRESS;
        out->page_idx = 0u;
        return true;
    }
    if (tlen == 2u && (tok[0] == 'p' || tok[0] == 'P') && tok[1] >= '1' && tok[1] <= '8') {
        out->type = KOLEOS_REMOTE_ACT_GOTO_PAGE;
        out->page_idx = (uint8_t)(tok[1] - '1');
        return true;
    }
    if (tlen == 1u && tok[0] >= '1' && tok[0] <= '8') {
        out->type = KOLEOS_REMOTE_ACT_GOTO_PAGE;
        out->page_idx = (uint8_t)(tok[0] - '1');
        return true;
    }
    return false;
}

bool koleos_remote_parse_rx_cmd(const uint8_t *data, size_t len, koleos_remote_action_t *out)
{
    char buf[128];
    size_t start = 0u;
    size_t end;

    if (data == NULL || out == NULL || len == 0u) {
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

    /* JSON format: {"page":"next"}, {"cmd":"prev"}, {"action":"home"}, {"page":3} */
    if (s[0] == '{') {
        const char *val = find_json_key(s, slen, "page");
        if (val == NULL) {
            val = find_json_key(s, slen, "cmd");
        }
        if (val == NULL) {
            val = find_json_key(s, slen, "action");
        }
        if (val == NULL) {
            return false;
        }
        size_t rem = slen - (size_t)(val - s);
        if (rem >= 2u && *val == '"') {
            val++;
            rem--;
            size_t tlen = 0u;
            while (tlen < rem && val[tlen] != '"') {
                tlen++;
            }
            if (tlen == rem) {
                return false;
            }
            return parse_page_token(val, tlen, out);
        }
        if (rem >= 1u && val[0] >= '1' && val[0] <= '8' &&
            (rem == 1u || !isdigit((unsigned char)val[1]))) {
            out->type = KOLEOS_REMOTE_ACT_GOTO_PAGE;
            out->page_idx = (uint8_t)(val[0] - '1');
            return true;
        }
        return false;
    }

    /* Prefixed text format: "PAGE:NEXT", "PAGE=3", "PAGE P4", "CMD:PREV" */
    if (slen > 5u && (ascii_ieq_n(s, "page", 4u) || ascii_ieq_n(s, "cmd", 3u))) {
        size_t off = ascii_ieq_n(s, "page", 4u) ? 4u : 3u;
        if (s[off] == ':' || s[off] == '=' || isspace((unsigned char)s[off])) {
            off++;
            while (off < slen && isspace((unsigned char)s[off])) {
                off++;
            }
            return parse_page_token(&s[off], slen - off, out);
        }
    }

    /* Direct command: "NEXT", "PREV", "HOME", "P1".."P8", "PG+", "PG-" */
    return parse_page_token(s, slen, out);
}

void koleos_remote_init(koleos_remote_state_t *st)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->dial_step_deg = 15u;
}

void koleos_remote_set_dial_cfg(koleos_remote_state_t *st, uint16_t cpr, uint16_t step_deg)
{
    if (st == NULL) {
        return;
    }
    if (cpr != 0u) {
        if (cpr < 12u) {
            cpr = 12u;
        } else if (cpr > 36000u) {
            cpr = 36000u;
        }
    }
    if (step_deg == 0u) {
        step_deg = 15u;
    } else if (step_deg > 180u) {
        step_deg = 180u;
    }
    st->dial_cpr = cpr;
    st->dial_step_deg = step_deg;
    st->radial_acc = 0;
}

int32_t koleos_remote_calc_dial_step(uint16_t cpr, uint16_t step_deg, int32_t span)
{
    if (step_deg == 0u) {
        step_deg = 15u;
    } else if (step_deg > 180u) {
        step_deg = 180u;
    }
    if (cpr != 0u) {
        if (cpr < 12u) {
            cpr = 12u;
        } else if (cpr > 36000u) {
            cpr = 36000u;
        }
        int32_t step = ((int32_t)cpr * (int32_t)step_deg + 180) / 360;
        return (step < 1) ? 1 : step;
    }
    if (span >= 1000) {
        return 15;
    }
    if (span >= 48) {
        int32_t step = span / 24;
        return (step < 1) ? 1 : step;
    }
    return 1;
}

/* ==================== HID Report Map (0x2A4B) Parser ==================== */

typedef struct {
    uint16_t usage_page;
    int32_t logical_min;
    int32_t logical_max;
    uint32_t report_size;
    uint32_t report_count;
    uint8_t report_id;
} hid_global_t;

#define HID_USAGE_QUEUE_MAX 32u

static uint32_t read_le_u(const uint8_t *p, uint8_t sz)
{
    uint32_t v = 0u;
    for (uint8_t i = 0u; i < sz; ++i) {
        v |= ((uint32_t)p[i]) << (8u * i);
    }
    return v;
}

static int32_t read_le_s(const uint8_t *p, uint8_t sz)
{
    uint32_t u = read_le_u(p, sz);
    if (sz == 1u && (u & 0x80u) != 0u) {
        return (int32_t)(u | 0xFFFFFF00u);
    }
    if (sz == 2u && (u & 0x8000u) != 0u) {
        return (int32_t)(u | 0xFFFF0000u);
    }
    return (int32_t)u;
}

static koleos_hid_report_entry_t *find_or_alloc_entry(koleos_hid_map_t *map, uint8_t report_id,
                                                      koleos_hid_kind_t kind)
{
    for (uint8_t i = 0u; i < map->count; ++i) {
        if (map->entries[i].report_id == report_id &&
            (map->entries[i].kind == kind || map->entries[i].kind == KOLEOS_HID_KIND_NONE)) {
            map->entries[i].kind = kind;
            return &map->entries[i];
        }
    }
    for (uint8_t i = 0u; i < map->count; ++i) {
        if (map->entries[i].report_id == report_id) {
            return &map->entries[i];
        }
    }
    if (map->count >= KOLEOS_HID_MAX_REPORTS) {
        return NULL;
    }
    koleos_hid_report_entry_t *e = &map->entries[map->count++];
    memset(e, 0, sizeof(*e));
    e->report_id = report_id;
    e->kind = kind;
    return e;
}

bool koleos_hid_parse_report_map(const uint8_t *desc, size_t len, koleos_hid_map_t *out)
{
    if (desc == NULL || out == NULL || len == 0u) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    hid_global_t g = {0};
    hid_global_t g_stack[4];
    uint8_t g_sp = 0u;

    uint32_t local_usages[HID_USAGE_QUEUE_MAX];
    uint8_t local_usage_cnt = 0u;
    uint32_t usage_min = 0u;
    uint32_t usage_max = 0u;
    bool has_usage_min = false;
    bool has_usage_max = false;

    uint8_t coll_depth = 0u;
    uint16_t app_usage_page = 0u;
    uint16_t app_usage = 0u;

    size_t i = 0u;
    while (i < len) {
        uint8_t prefix = desc[i++];
        if (prefix == 0xFEu) {
            /* Long item */
            if (i + 2u > len) {
                break;
            }
            uint8_t dsz = desc[i];
            i += 2u + (size_t)dsz;
            continue;
        }
        uint8_t sz_code = (uint8_t)(prefix & 0x03u);
        uint8_t sz = (sz_code == 3u) ? 4u : sz_code;
        uint8_t type = (uint8_t)((prefix >> 2u) & 0x03u);
        uint8_t tag = (uint8_t)((prefix >> 4u) & 0x0Fu);
        if (i + sz > len) {
            break;
        }
        const uint8_t *dp = &desc[i];
        uint32_t uval = read_le_u(dp, sz);
        int32_t sval = read_le_s(dp, sz);
        i += sz;

        if (type == 1u) {
            /* Global */
            switch (tag) {
            case 0x0u: /* Usage Page */
                g.usage_page = (uint16_t)uval;
                break;
            case 0x1u: /* Logical Minimum */
                g.logical_min = sval;
                break;
            case 0x2u: /* Logical Maximum */
                g.logical_max = sval;
                break;
            case 0x7u: /* Report Size */
                g.report_size = uval;
                break;
            case 0x8u: /* Report ID */
                g.report_id = (uint8_t)uval;
                break;
            case 0x9u: /* Report Count */
                g.report_count = uval;
                break;
            case 0xAu: /* Push */
                if (g_sp < 4u) {
                    g_stack[g_sp++] = g;
                }
                break;
            case 0xBu: /* Pop */
                if (g_sp > 0u) {
                    g = g_stack[--g_sp];
                }
                break;
            default:
                break;
            }
        } else if (type == 2u) {
            /* Local */
            switch (tag) {
            case 0x0u: { /* Usage */
                uint32_t full = (sz <= 2u) ? (((uint32_t)g.usage_page << 16u) | (uval & 0xFFFFu)) : uval;
                if (local_usage_cnt < HID_USAGE_QUEUE_MAX) {
                    local_usages[local_usage_cnt++] = full;
                }
                break;
            }
            case 0x1u: /* Usage Minimum */
                usage_min = (sz <= 2u) ? (((uint32_t)g.usage_page << 16u) | (uval & 0xFFFFu)) : uval;
                has_usage_min = true;
                break;
            case 0x2u: /* Usage Maximum */
                usage_max = (sz <= 2u) ? (((uint32_t)g.usage_page << 16u) | (uval & 0xFFFFu)) : uval;
                has_usage_max = true;
                break;
            default:
                break;
            }
        } else if (type == 0u) {
            /* Main */
            if (tag == 0xAu) {
                /* Collection */
                if (coll_depth == 0u) {
                    app_usage_page = g.usage_page;
                    if (local_usage_cnt > 0u) {
                        app_usage = (uint16_t)(local_usages[0] & 0xFFFFu);
                        app_usage_page = (uint16_t)(local_usages[0] >> 16u);
                    } else {
                        app_usage = 0u;
                    }
                }
                coll_depth++;
            } else if (tag == 0xCu) {
                /* End Collection */
                if (coll_depth > 0u) {
                    coll_depth--;
                }
                if (coll_depth == 0u) {
                    app_usage_page = 0u;
                    app_usage = 0u;
                }
            } else if (tag == 0x8u) {
                /* Input item */
                bool is_const = (uval & 0x01u) != 0u;
                bool is_var = (uval & 0x02u) != 0u;
                uint32_t bits = g.report_size * g.report_count;

                koleos_hid_kind_t kind = KOLEOS_HID_KIND_NONE;
                if (app_usage_page == 0x01u && app_usage == 0x0Eu) {
                    kind = KOLEOS_HID_KIND_RADIAL;
                } else if (app_usage_page == 0x0Cu || g.usage_page == 0x0Cu) {
                    kind = KOLEOS_HID_KIND_CONSUMER;
                } else if ((app_usage_page == 0x01u && (app_usage == 0x06u || app_usage == 0x07u)) ||
                           g.usage_page == 0x07u) {
                    kind = KOLEOS_HID_KIND_KEYBOARD;
                } else if (app_usage_page == 0x0Du || g.usage_page == 0x0Du) {
                    kind = KOLEOS_HID_KIND_DIGITIZER_ABS;
                } else if (app_usage_page == 0x01u && (app_usage == 0x02u || app_usage == 0x01u)) {
                    /* Some rotary knobs expose Dial (0x37) inside Generic Desktop 0x01/0x01 */
                    bool has_dial_u = false;
                    for (uint32_t k = 0u; k < local_usage_cnt; ++k) {
                        if (local_usages[k] == 0x00010037u) {
                            has_dial_u = true;
                            break;
                        }
                    }
                    kind = has_dial_u ? KOLEOS_HID_KIND_RADIAL : KOLEOS_HID_KIND_MOUSE_REL;
                }

                if (kind != KOLEOS_HID_KIND_NONE && bits > 0u) {
                    koleos_hid_report_entry_t *e = find_or_alloc_entry(out, g.report_id, kind);
                    if (e != NULL) {
                        uint16_t start_bit = e->total_bits;

                        if (!is_const) {
                            if (kind == KOLEOS_HID_KIND_CONSUMER) {
                                if (is_var && g.report_size == 1u) {
                                    if (e->consumer_bit_count == 0u) {
                                        e->consumer_bit_start = start_bit;
                                        e->consumer_is_bitfield = true;
                                    }
                                    for (uint32_t k = 0u; k < g.report_count; ++k) {
                                        uint16_t bit_idx = (uint16_t)((start_bit - e->consumer_bit_start) + k);
                                        if (bit_idx >= KOLEOS_HID_MAX_BIT_USAGES) {
                                            break;
                                        }
                                        uint16_t u = 0u;
                                        if (k < local_usage_cnt) {
                                            u = (uint16_t)(local_usages[k] & 0xFFFFu);
                                        } else if (has_usage_min && has_usage_max &&
                                                   usage_min + k <= usage_max) {
                                            u = (uint16_t)((usage_min + k) & 0xFFFFu);
                                        }
                                        e->consumer_bit_usages[bit_idx] = u;
                                        if (bit_idx + 1u > e->consumer_bit_count) {
                                            e->consumer_bit_count = (uint8_t)(bit_idx + 1u);
                                        }
                                    }
                                } else if (!is_var && (g.report_size == 8u || g.report_size == 16u)) {
                                    e->consumer_arr_bit_off = start_bit;
                                    e->consumer_arr_elem_bits = (uint8_t)g.report_size;
                                    e->consumer_arr_count = (uint8_t)((g.report_count > KOLEOS_HID_MAX_ARRAY_SLOTS)
                                                                          ? KOLEOS_HID_MAX_ARRAY_SLOTS
                                                                          : g.report_count);
                                }
                            } else if (kind == KOLEOS_HID_KIND_KEYBOARD) {
                                if (!is_var && g.usage_page == 0x07u && g.report_size == 8u) {
                                    e->kb_arr_bit_off = start_bit;
                                    e->kb_arr_count = (uint8_t)((g.report_count > KOLEOS_HID_MAX_ARRAY_SLOTS)
                                                                    ? KOLEOS_HID_MAX_ARRAY_SLOTS
                                                                    : g.report_count);
                                } else if (is_var && g.usage_page == 0x07u && g.report_size == 1u) {
                                    /* Bitfield keyboard (modifier bits e.g. E0..E7 or raw key bits) */
                                    if (!has_usage_min || (usage_min & 0xFFFFu) < 0xE0u) {
                                        if (e->kb_bit_count == 0u) {
                                            e->kb_bit_start = start_bit;
                                            e->kb_is_bitfield = true;
                                        }
                                        for (uint32_t k = 0u; k < g.report_count; ++k) {
                                            uint16_t bit_idx = (uint16_t)((start_bit - e->kb_bit_start) + k);
                                            if (bit_idx >= KOLEOS_HID_MAX_BIT_USAGES) {
                                                break;
                                            }
                                            uint8_t kc = 0u;
                                            if (k < local_usage_cnt) {
                                                kc = (uint8_t)(local_usages[k] & 0xFFu);
                                            } else if (has_usage_min && has_usage_max &&
                                                       usage_min + k <= usage_max) {
                                                kc = (uint8_t)((usage_min + k) & 0xFFu);
                                            }
                                            e->kb_bit_usages[bit_idx] = kc;
                                            if (bit_idx + 1u > e->kb_bit_count) {
                                                e->kb_bit_count = (uint8_t)(bit_idx + 1u);
                                            }
                                        }
                                    }
                                }
                            } else if (kind == KOLEOS_HID_KIND_MOUSE_REL) {
                                if (is_var && g.usage_page == 0x09u && g.report_size == 1u) {
                                    e->mouse_btn_bit_off = start_bit;
                                    e->mouse_btn_count = (uint8_t)g.report_count;
                                } else if (is_var && g.usage_page == 0x01u) {
                                    for (uint32_t k = 0u; k < g.report_count; ++k) {
                                        uint16_t bo = (uint16_t)(start_bit + k * g.report_size);
                                        uint16_t u = (k < local_usage_cnt)
                                                         ? (uint16_t)(local_usages[k] & 0xFFFFu)
                                                         : (uint16_t)((has_usage_min ? (usage_min + k) : 0u) & 0xFFFFu);
                                        if (u == 0x30u) {
                                            e->mouse_has_x = true;
                                            e->mouse_x_bit_off = bo;
                                            e->mouse_x_bits = (uint8_t)g.report_size;
                                        } else if (u == 0x31u) {
                                            e->mouse_has_y = true;
                                            e->mouse_y_bit_off = bo;
                                            e->mouse_y_bits = (uint8_t)g.report_size;
                                        } else if (u == 0x38u) {
                                            e->mouse_has_wheel = true;
                                            e->mouse_w_bit_off = bo;
                                            e->mouse_w_bits = (uint8_t)g.report_size;
                                        }
                                    }
                                }
                            } else if (kind == KOLEOS_HID_KIND_DIGITIZER_ABS) {
                                if (is_var) {
                                    for (uint32_t k = 0u; k < g.report_count; ++k) {
                                        uint16_t bo = (uint16_t)(start_bit + k * g.report_size);
                                        uint32_t full_u = (k < local_usage_cnt)
                                                              ? local_usages[k]
                                                              : (has_usage_min ? (usage_min + k) : 0u);
                                        uint16_t up = (uint16_t)(full_u >> 16u);
                                        uint16_t u = (uint16_t)(full_u & 0xFFFFu);
                                        if (up == 0x0Du && u == 0x42u) {
                                            e->dig_has_tip = true;
                                            e->dig_tip_bit_off = bo;
                                        } else if (up == 0x01u && u == 0x30u) {
                                            e->dig_has_x = true;
                                            e->dig_x_bit_off = bo;
                                            e->dig_x_bits = (uint8_t)g.report_size;
                                            e->dig_x_min = g.logical_min;
                                            e->dig_x_max = g.logical_max;
                                        } else if (up == 0x01u && u == 0x31u) {
                                            e->dig_has_y = true;
                                            e->dig_y_bit_off = bo;
                                            e->dig_y_bits = (uint8_t)g.report_size;
                                            e->dig_y_min = g.logical_min;
                                            e->dig_y_max = g.logical_max;
                                        }
                                    }
                                }
                            } else if (kind == KOLEOS_HID_KIND_RADIAL) {
                                if (is_var) {
                                    for (uint32_t k = 0u; k < g.report_count; ++k) {
                                        uint16_t bo = (uint16_t)(start_bit + k * g.report_size);
                                        uint32_t full_u = (k < local_usage_cnt)
                                                              ? local_usages[k]
                                                              : (has_usage_min ? (usage_min + k) : 0u);
                                        uint16_t up = (uint16_t)(full_u >> 16u);
                                        uint16_t u = (uint16_t)(full_u & 0xFFFFu);
                                        if (up == 0x09u && u == 0x01u && !e->radial_has_btn) {
                                            e->radial_has_btn = true;
                                            e->radial_btn_bit_off = bo;
                                        } else if (up == 0x01u && u == 0x37u && !e->radial_has_dial) {
                                            e->radial_has_dial = true;
                                            e->radial_dial_bit_off = bo;
                                            e->radial_dial_bits = (uint8_t)g.report_size;
                                            e->radial_dial_min = g.logical_min;
                                            e->radial_dial_max = g.logical_max;
                                        }
                                    }
                                }
                            }
                        }
                        e->total_bits = (uint16_t)(e->total_bits + bits);
                    }
                }
            } else if (tag == 0x9u) {
                /* Output item: capture Simple Haptic Controller fields (Usage Page 0x0E) */
                bool is_const = (uval & 0x01u) != 0u;
                uint32_t bits = g.report_size * g.report_count;
                if (bits > 0u && g.usage_page == 0x0Eu) {
                    if (!out->has_haptic_out || out->haptic_report_id == g.report_id) {
                        uint16_t start_bit = out->haptic_out_bits;
                        out->has_haptic_out = true;
                        out->haptic_report_id = g.report_id;
                        if (!is_const) {
                            for (uint32_t k = 0u; k < g.report_count; ++k) {
                                uint16_t bo = (uint16_t)(start_bit + k * g.report_size);
                                uint32_t full_u = (k < local_usage_cnt)
                                                      ? local_usages[k]
                                                      : (has_usage_min ? (usage_min + k) : 0u);
                                uint16_t u = (uint16_t)(full_u & 0xFFFFu);
                                if (u == 0x21u && !out->haptic_has_wf) {
                                    out->haptic_has_wf = true;
                                    out->haptic_wf_bit_off = bo;
                                    out->haptic_wf_bits = (uint8_t)g.report_size;
                                } else if (u == 0x22u && !out->haptic_has_assoc) {
                                    out->haptic_has_assoc = true;
                                    out->haptic_assoc_bit_off = bo;
                                    out->haptic_assoc_bits = (uint8_t)g.report_size;
                                } else if (u == 0x23u && !out->haptic_has_intensity) {
                                    out->haptic_has_intensity = true;
                                    out->haptic_intensity_bit_off = bo;
                                    out->haptic_intensity_bits = (uint8_t)g.report_size;
                                } else if (u == 0x24u && !out->haptic_has_repeat) {
                                    out->haptic_has_repeat = true;
                                    out->haptic_repeat_bit_off = bo;
                                    out->haptic_repeat_bits = (uint8_t)g.report_size;
                                } else if (u == 0x25u && !out->haptic_has_retrigger) {
                                    out->haptic_has_retrigger = true;
                                    out->haptic_retrigger_bit_off = bo;
                                    out->haptic_retrigger_bits = (uint8_t)g.report_size;
                                }
                            }
                        }
                        out->haptic_out_bits = (uint16_t)(out->haptic_out_bits + bits);
                    }
                }
            }
            /* Main items clear Local state */
            local_usage_cnt = 0u;
            usage_min = 0u;
            usage_max = 0u;
            has_usage_min = false;
            has_usage_max = false;
        }
    }

    out->valid = (out->count > 0u);
    return out->valid;
}

/* ==================== HID Input Decoder & Action State Machine ==================== */

static uint32_t read_bits_u(const uint8_t *data, size_t len, uint16_t bit_off, uint8_t bit_cnt)
{
    if (bit_cnt == 0u || bit_cnt > 32u) {
        return 0u;
    }
    uint32_t res = 0u;
    for (uint8_t i = 0u; i < bit_cnt; ++i) {
        uint16_t b = (uint16_t)(bit_off + i);
        size_t byte_idx = b / 8u;
        uint8_t bit_idx = (uint8_t)(b % 8u);
        if (byte_idx < len) {
            if ((data[byte_idx] & (1u << bit_idx)) != 0u) {
                res |= (1u << i);
            }
        }
    }
    return res;
}

static int32_t read_bits_s(const uint8_t *data, size_t len, uint16_t bit_off, uint8_t bit_cnt)
{
    uint32_t u = read_bits_u(data, len, bit_off, bit_cnt);
    if (bit_cnt > 0u && bit_cnt < 32u && (u & (1u << (bit_cnt - 1u))) != 0u) {
        u |= (~0u << bit_cnt);
    }
    return (int32_t)u;
}

static void write_bits_u(uint8_t *data, size_t len, uint16_t bit_off, uint8_t bit_cnt, uint32_t val)
{
    if (bit_cnt == 0u || bit_cnt > 32u) {
        return;
    }
    for (uint8_t i = 0u; i < bit_cnt; ++i) {
        uint16_t b = (uint16_t)(bit_off + i);
        size_t byte_idx = b / 8u;
        uint8_t bit_idx = (uint8_t)(b % 8u);
        if (byte_idx < len) {
            if (((val >> i) & 1u) != 0u) {
                data[byte_idx] |= (uint8_t)(1u << bit_idx);
            } else {
                data[byte_idx] &= (uint8_t)(~(1u << bit_idx));
            }
        }
    }
}

size_t koleos_hid_build_haptic_report(const koleos_hid_map_t *map, koleos_haptic_kind_t kind,
                                      uint8_t *out, size_t out_cap)
{
    if (map == NULL || !map->has_haptic_out || !map->haptic_has_wf ||
        kind == KOLEOS_HAPTIC_NONE || out == NULL || out_cap == 0u) {
        return 0u;
    }
    size_t nbytes = (size_t)((map->haptic_out_bits + 7u) / 8u);
    if (nbytes == 0u || nbytes > out_cap) {
        return 0u;
    }
    memset(out, 0, nbytes);

    /* HID Simple Haptic Controller waveform ordinals:
     * 0x1003 Click, 0x1004 Buzz, 0x1006 Press. */
    uint32_t wf = 0x1003u;
    uint32_t intensity = 48u;
    uint32_t repeat = 0u;
    uint32_t retrigger = 0u;

    switch (kind) {
    case KOLEOS_HAPTIC_DETENT:
        wf = 0x1003u;
        intensity = 42u;
        repeat = 0u;
        break;
    case KOLEOS_HAPTIC_CLICK:
        wf = 0x1006u;
        intensity = 72u;
        repeat = 0u;
        break;
    case KOLEOS_HAPTIC_CONFIRM:
        wf = 0x1003u;
        intensity = 88u;
        repeat = 1u;
        retrigger = 65u;
        break;
    case KOLEOS_HAPTIC_ALERT:
        wf = 0x1004u;
        intensity = 100u;
        repeat = 2u;
        retrigger = 90u;
        break;
    case KOLEOS_HAPTIC_NONE:
    default:
        return 0u;
    }

    write_bits_u(out, nbytes, map->haptic_wf_bit_off, map->haptic_wf_bits, wf);
    if (map->haptic_has_intensity) {
        write_bits_u(out, nbytes, map->haptic_intensity_bit_off, map->haptic_intensity_bits, intensity);
    }
    if (map->haptic_has_repeat) {
        write_bits_u(out, nbytes, map->haptic_repeat_bit_off, map->haptic_repeat_bits, repeat);
    }
    if (map->haptic_has_retrigger && retrigger > 0u) {
        write_bits_u(out, nbytes, map->haptic_retrigger_bit_off, map->haptic_retrigger_bits, retrigger);
    }
    return nbytes;
}

static bool map_consumer_usage(uint16_t usage, koleos_remote_action_t *act)
{
    memset(act, 0, sizeof(*act));
    switch (usage) {
    case 0x00B5u: /* Scan Next Track */
    case 0x00B3u: /* Fast Forward */
    case 0x00E9u: /* Volume Increment */
    case 0x009Cu: /* Channel Increment */
    case 0x0227u: /* AC Refresh */
    case 0x0225u: /* AC Forward */
        act->type = KOLEOS_REMOTE_ACT_NEXT_PAGE;
        return true;

    case 0x00B6u: /* Scan Previous Track */
    case 0x00B4u: /* Rewind */
    case 0x00EAu: /* Volume Decrement */
    case 0x009Du: /* Channel Decrement */
    case 0x0224u: /* AC Back */
        act->type = KOLEOS_REMOTE_ACT_PREV_PAGE;
        return true;

    case 0x00CDu: /* Play / Pause */
    case 0x00B0u: /* Play */
    case 0x00B7u: /* Stop */
    case 0x00E2u: /* Mute */
    case 0x0223u: /* AC Home */
    case 0x0040u: /* Menu */
    case 0x0041u: /* Menu Pick */
    case 0x0065u: /* Snapshot / Camera shutter */
        act->type = KOLEOS_REMOTE_ACT_HOME_P1;
        return true;

    default:
        return false;
    }
}

static bool map_keyboard_code(uint8_t kc, koleos_remote_action_t *act)
{
    memset(act, 0, sizeof(*act));
    switch (kc) {
    case 0x4Fu: /* Right Arrow */
    case 0x51u: /* Down Arrow */
    case 0x4Eu: /* Page Down */
    case 0x80u: /* Keyboard Volume Up */
        act->type = KOLEOS_REMOTE_ACT_NEXT_PAGE;
        return true;

    case 0x50u: /* Left Arrow */
    case 0x52u: /* Up Arrow */
    case 0x4Bu: /* Page Up */
    case 0x81u: /* Keyboard Volume Down */
        act->type = KOLEOS_REMOTE_ACT_PREV_PAGE;
        return true;

    case 0x4Au: /* Home */
    case 0x28u: /* Return / Enter */
    case 0x2Cu: /* Spacebar */
    case 0x29u: /* Escape */
    case 0x7Fu: /* Mute */
    case 0xE8u: /* Media Play/Pause (custom/Linux HID) */
        act->type = KOLEOS_REMOTE_ACT_HOME_P1;
        return true;

    default:
        if (kc >= 0x1Eu && kc <= 0x25u) { /* '1'..'8' */
            act->type = KOLEOS_REMOTE_ACT_GOTO_PAGE;
            act->page_idx = (uint8_t)(kc - 0x1Eu);
            return true;
        }
        return false;
    }
}

static bool push_button_sample(koleos_remote_state_t *st, const koleos_remote_action_t *sample,
                               uint32_t now_ms, koleos_remote_action_t *out_act)
{
    memset(out_act, 0, sizeof(*out_act));

    if (sample->type != KOLEOS_REMOTE_ACT_NONE) {
        if (!st->hold_armed || st->held_act.type != sample->type ||
            st->held_act.page_idx != sample->page_idx) {
            st->hold_armed = true;
            st->held_act = *sample;
            st->press_ms = now_ms;
            st->long_fired = false;

            /* Dedicated HOME / GOTO fires immediately on press edge (with debounce). */
            if (sample->type == KOLEOS_REMOTE_ACT_HOME_P1 ||
                sample->type == KOLEOS_REMOTE_ACT_GOTO_PAGE) {
                st->long_fired = true;
                if (st->last_emit_ms == 0u ||
                    (uint32_t)(now_ms - st->last_emit_ms) >= KOLEOS_REMOTE_DEBOUNCE_MS) {
                    st->last_emit_ms = now_ms;
                    *out_act = *sample;
                    return true;
                }
            }
        }
        return false;
    }

    /* Released: fire NEXT / PREV if not already consumed by long-press HOME_P1. */
    bool emitted = false;
    if (st->hold_armed && !st->long_fired) {
        if (st->held_act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE ||
            st->held_act.type == KOLEOS_REMOTE_ACT_PREV_PAGE) {
            if (st->last_emit_ms == 0u ||
                (uint32_t)(now_ms - st->last_emit_ms) >= KOLEOS_REMOTE_DEBOUNCE_MS) {
                st->last_emit_ms = now_ms;
                *out_act = st->held_act;
                emitted = true;
            }
        }
    }
    st->hold_armed = false;
    st->long_fired = false;
    memset(&st->held_act, 0, sizeof(st->held_act));
    return emitted;
}

static bool handle_mouse_rel(koleos_remote_state_t *st, const koleos_hid_report_entry_t *e,
                             const uint8_t *data, size_t len, uint32_t now_ms,
                             koleos_remote_action_t *out_act)
{
    int32_t dx = e->mouse_has_x ? read_bits_s(data, len, e->mouse_x_bit_off, e->mouse_x_bits) : 0;
    int32_t dy = e->mouse_has_y ? read_bits_s(data, len, e->mouse_y_bit_off, e->mouse_y_bits) : 0;
    int32_t wheel = e->mouse_has_wheel ? read_bits_s(data, len, e->mouse_w_bit_off, e->mouse_w_bits) : 0;
    uint32_t btns = (e->mouse_btn_count > 0u)
                        ? read_bits_u(data, len, e->mouse_btn_bit_off, e->mouse_btn_count)
                        : 0u;

    if (wheel != 0) {
        if (st->last_swipe_emit_ms == 0u ||
            (uint32_t)(now_ms - st->last_swipe_emit_ms) >= KOLEOS_REMOTE_SWIPE_COOLDOWN_MS) {
            st->last_swipe_emit_ms = now_ms;
            out_act->type = (wheel < 0) ? KOLEOS_REMOTE_ACT_NEXT_PAGE : KOLEOS_REMOTE_ACT_PREV_PAGE;
            out_act->page_idx = 0u;
            return true;
        }
        return false;
    }

    if (dx == 0 && dy == 0 && (btns & 0x01u) == 0u && st->swipe_active) {
        st->swipe_active = false;
        st->swipe_acc_x = 0;
        st->swipe_acc_y = 0;
        return false;
    }

    if (dx != 0 || dy != 0) {
        if (!st->swipe_active || (uint32_t)(now_ms - st->swipe_start_ms) > KOLEOS_REMOTE_SWIPE_TIMEOUT_MS) {
            st->swipe_active = true;
            st->swipe_start_ms = now_ms;
            st->swipe_acc_x = 0;
            st->swipe_acc_y = 0;
        }
        st->swipe_acc_x += dx;
        st->swipe_acc_y += dy;

        int32_t ax = (st->swipe_acc_x < 0) ? -st->swipe_acc_x : st->swipe_acc_x;
        int32_t ay = (st->swipe_acc_y < 0) ? -st->swipe_acc_y : st->swipe_acc_y;
        if (ax >= KOLEOS_REMOTE_SWIPE_THRESH_REL || ay >= KOLEOS_REMOTE_SWIPE_THRESH_REL) {
            st->swipe_active = false;
            int32_t sx = st->swipe_acc_x;
            int32_t sy = st->swipe_acc_y;
            st->swipe_acc_x = 0;
            st->swipe_acc_y = 0;
            if (st->last_swipe_emit_ms == 0u ||
                (uint32_t)(now_ms - st->last_swipe_emit_ms) >= KOLEOS_REMOTE_SWIPE_COOLDOWN_MS) {
                st->last_swipe_emit_ms = now_ms;
                if (ax >= ay) {
                    out_act->type = (sx > 0) ? KOLEOS_REMOTE_ACT_NEXT_PAGE : KOLEOS_REMOTE_ACT_PREV_PAGE;
                } else {
                    /* Phone swipe up (dy < 0) = Next item; swipe down (dy > 0) = Prev item */
                    out_act->type = (sy < 0) ? KOLEOS_REMOTE_ACT_NEXT_PAGE : KOLEOS_REMOTE_ACT_PREV_PAGE;
                }
                out_act->page_idx = 0u;
                return true;
            }
        }
    }
    return false;
}

static bool handle_digitizer_abs(koleos_remote_state_t *st, const koleos_hid_report_entry_t *e,
                                 const uint8_t *data, size_t len, uint32_t now_ms,
                                 koleos_remote_action_t *out_act)
{
    bool tip = e->dig_has_tip ? (read_bits_u(data, len, e->dig_tip_bit_off, 1u) != 0u) : true;
    int32_t x = e->dig_has_x ? read_bits_s(data, len, e->dig_x_bit_off, e->dig_x_bits) : 0;
    int32_t y = e->dig_has_y ? read_bits_s(data, len, e->dig_y_bit_off, e->dig_y_bits) : 0;

    if (tip) {
        if (!st->touch_down) {
            st->touch_down = true;
            st->touch_start_x = x;
            st->touch_start_y = y;
        }
        st->touch_last_x = x;
        st->touch_last_y = y;
        return false;
    }

    if (!st->touch_down) {
        return false;
    }
    st->touch_down = false;

    int32_t dx = st->touch_last_x - st->touch_start_x;
    int32_t dy = st->touch_last_y - st->touch_start_y;
    int32_t span_x = (e->dig_x_max > e->dig_x_min) ? (e->dig_x_max - e->dig_x_min) : 1000;
    int32_t span_y = (e->dig_y_max > e->dig_y_min) ? (e->dig_y_max - e->dig_y_min) : 1000;
    int32_t thresh_x = span_x / 10;
    int32_t thresh_y = span_y / 10;
    if (thresh_x < 10) {
        thresh_x = 10;
    }
    if (thresh_y < 10) {
        thresh_y = 10;
    }

    int32_t ax = (dx < 0) ? -dx : dx;
    int32_t ay = (dy < 0) ? -dy : dy;
    if (ax < thresh_x && ay < thresh_y) {
        return false;
    }
    if (st->last_swipe_emit_ms != 0u &&
        (uint32_t)(now_ms - st->last_swipe_emit_ms) < KOLEOS_REMOTE_SWIPE_COOLDOWN_MS) {
        return false;
    }
    st->last_swipe_emit_ms = now_ms;
    if (ax >= ay) {
        out_act->type = (dx > 0) ? KOLEOS_REMOTE_ACT_NEXT_PAGE : KOLEOS_REMOTE_ACT_PREV_PAGE;
    } else {
        out_act->type = (dy < 0) ? KOLEOS_REMOTE_ACT_NEXT_PAGE : KOLEOS_REMOTE_ACT_PREV_PAGE;
    }
    out_act->page_idx = 0u;
    return true;
}

static bool handle_radial(koleos_remote_state_t *st, const koleos_hid_report_entry_t *e,
                          const uint8_t *data, size_t len, uint32_t now_ms,
                          koleos_remote_action_t *out_act)
{
    bool btn = e->radial_has_btn
                   ? (read_bits_u(data, len, e->radial_btn_bit_off, 1u) != 0u)
                   : false;
    int32_t dial = e->radial_has_dial
                       ? read_bits_s(data, len, e->radial_dial_bit_off, e->radial_dial_bits)
                       : 0;

    /* Button edge tracking (short click on release, long press in tick). */
    if (btn && !st->radial_btn_down) {
        st->radial_btn_down = true;
        st->radial_long_fired = false;
        st->radial_press_ms = now_ms;
    } else if (!btn && st->radial_btn_down) {
        st->radial_btn_down = false;
        if (!st->radial_long_fired) {
            st->radial_long_fired = true;
            if (st->last_emit_ms == 0u ||
                (uint32_t)(now_ms - st->last_emit_ms) >= 80u) {
                st->last_emit_ms = now_ms;
                st->radial_acc = 0;
                out_act->type = KOLEOS_REMOTE_ACT_CLICK;
                out_act->page_idx = 0u;
                return true;
            }
        }
        st->radial_long_fired = false;
    }

    if (dial != 0) {
        int32_t span = (e->radial_dial_max > e->radial_dial_min)
                           ? (e->radial_dial_max - e->radial_dial_min)
                           : 0;
        int32_t step = koleos_remote_calc_dial_step(st->dial_cpr, st->dial_step_deg, span);

        st->radial_acc += dial;
        if (st->radial_acc >= step) {
            st->radial_acc = 0;
            /* Only cancel a pending click once rotation crosses a real detent step,
             * avoiding spurious cancellation from ±1 count press jitter. */
            if (st->radial_btn_down) {
                st->radial_long_fired = true;
            }
            if (st->radial_last_step_ms == 0u ||
                (uint32_t)(now_ms - st->radial_last_step_ms) >= KOLEOS_REMOTE_RADIAL_MIN_MS) {
                st->radial_last_step_ms = now_ms;
                out_act->type = KOLEOS_REMOTE_ACT_DIAL_CW;
                out_act->page_idx = 0u;
                return true;
            }
        } else if (st->radial_acc <= -step) {
            st->radial_acc = 0;
            if (st->radial_btn_down) {
                st->radial_long_fired = true;
            }
            if (st->radial_last_step_ms == 0u ||
                (uint32_t)(now_ms - st->radial_last_step_ms) >= KOLEOS_REMOTE_RADIAL_MIN_MS) {
                st->radial_last_step_ms = now_ms;
                out_act->type = KOLEOS_REMOTE_ACT_DIAL_CCW;
                out_act->page_idx = 0u;
                return true;
            }
        }
    }
    return false;
}

static const koleos_hid_report_entry_t *find_map_entry(const koleos_hid_map_t *map, uint8_t report_id)
{
    if (map == NULL || !map->valid) {
        return NULL;
    }
    for (uint8_t i = 0u; i < map->count; ++i) {
        if (map->entries[i].report_id == report_id) {
            return &map->entries[i];
        }
    }
    /* Only fall back to the sole entry for report-ID-less devices (rid==0).
     * Multi-report peripherals like Surface Dial emit unrelated reports (e.g. rid=50)
     * that must never be decoded as rid=1 radial input. */
    if (map->count == 1u && (report_id == 0u || map->entries[0].report_id == 0u)) {
        return &map->entries[0];
    }
    return NULL;
}

bool koleos_remote_on_hid_report(koleos_remote_state_t *st, const koleos_hid_map_t *map,
                                 uint8_t report_id, const uint8_t *data, size_t len,
                                 uint32_t now_ms, koleos_remote_action_t *out_act)
{
    if (st == NULL || data == NULL || len == 0u || out_act == NULL) {
        return false;
    }
    memset(out_act, 0, sizeof(*out_act));

    const koleos_hid_report_entry_t *e = find_map_entry(map, report_id);
    if (e == NULL) {
        /* Fallback when Report Map is missing: 8-byte boot keyboard or 2-byte Consumer Usage LE */
        koleos_remote_action_t sample = {0};
        if (len == 8u) {
            for (size_t i = 2u; i < 8u; ++i) {
                if (data[i] != 0u && map_keyboard_code(data[i], &sample)) {
                    break;
                }
            }
            return push_button_sample(st, &sample, now_ms, out_act);
        }
        if (len == 2u) {
            uint16_t usage = (uint16_t)data[0] | ((uint16_t)data[1] << 8u);
            (void)map_consumer_usage(usage, &sample);
            return push_button_sample(st, &sample, now_ms, out_act);
        }
        return false;
    }

    switch (e->kind) {
    case KOLEOS_HID_KIND_CONSUMER: {
        koleos_remote_action_t sample = {0};
        if (e->consumer_is_bitfield) {
            for (uint8_t b = 0u; b < e->consumer_bit_count; ++b) {
                if (read_bits_u(data, len, (uint16_t)(e->consumer_bit_start + b), 1u) != 0u &&
                    e->consumer_bit_usages[b] != 0u) {
                    if (map_consumer_usage(e->consumer_bit_usages[b], &sample)) {
                        break;
                    }
                }
            }
        } else if (e->consumer_arr_count > 0u) {
            for (uint8_t slot = 0u; slot < e->consumer_arr_count; ++slot) {
                uint16_t bo = (uint16_t)(e->consumer_arr_bit_off + slot * e->consumer_arr_elem_bits);
                uint16_t usage = (uint16_t)read_bits_u(data, len, bo, e->consumer_arr_elem_bits);
                if (usage != 0u && map_consumer_usage(usage, &sample)) {
                    break;
                }
            }
        }
        return push_button_sample(st, &sample, now_ms, out_act);
    }

    case KOLEOS_HID_KIND_KEYBOARD: {
        koleos_remote_action_t sample = {0};
        if (e->kb_is_bitfield) {
            for (uint8_t b = 0u; b < e->kb_bit_count; ++b) {
                if (read_bits_u(data, len, (uint16_t)(e->kb_bit_start + b), 1u) != 0u &&
                    e->kb_bit_usages[b] != 0u) {
                    if (map_keyboard_code(e->kb_bit_usages[b], &sample)) {
                        break;
                    }
                }
            }
        } else if (e->kb_arr_count > 0u) {
            for (uint8_t slot = 0u; slot < e->kb_arr_count; ++slot) {
                uint16_t bo = (uint16_t)(e->kb_arr_bit_off + slot * 8u);
                uint8_t kc = (uint8_t)read_bits_u(data, len, bo, 8u);
                if (kc != 0u && map_keyboard_code(kc, &sample)) {
                    break;
                }
            }
        }
        return push_button_sample(st, &sample, now_ms, out_act);
    }

    case KOLEOS_HID_KIND_MOUSE_REL:
        return handle_mouse_rel(st, e, data, len, now_ms, out_act);

    case KOLEOS_HID_KIND_DIGITIZER_ABS:
        return handle_digitizer_abs(st, e, data, len, now_ms, out_act);

    case KOLEOS_HID_KIND_RADIAL:
        return handle_radial(st, e, data, len, now_ms, out_act);

    case KOLEOS_HID_KIND_NONE:
    default:
        return false;
    }
}

bool koleos_remote_tick(koleos_remote_state_t *st, uint32_t now_ms,
                        koleos_remote_action_t *out_act)
{
    if (st == NULL || out_act == NULL) {
        return false;
    }
    memset(out_act, 0, sizeof(*out_act));

    if (st->hold_armed && !st->long_fired &&
        (st->held_act.type == KOLEOS_REMOTE_ACT_NEXT_PAGE ||
         st->held_act.type == KOLEOS_REMOTE_ACT_PREV_PAGE) &&
        (uint32_t)(now_ms - st->press_ms) >= KOLEOS_REMOTE_LONG_PRESS_MS) {
        st->long_fired = true;
        st->last_emit_ms = now_ms;
        out_act->type = KOLEOS_REMOTE_ACT_HOME_P1;
        out_act->page_idx = 0u;
        return true;
    }

    if (st->radial_btn_down && !st->radial_long_fired &&
        (uint32_t)(now_ms - st->radial_press_ms) >= KOLEOS_REMOTE_LONG_PRESS_MS) {
        st->radial_long_fired = true;
        st->last_emit_ms = now_ms;
        out_act->type = KOLEOS_REMOTE_ACT_LONG_PRESS;
        out_act->page_idx = 0u;
        return true;
    }

    if (st->swipe_active &&
        (uint32_t)(now_ms - st->swipe_start_ms) > KOLEOS_REMOTE_SWIPE_TIMEOUT_MS) {
        st->swipe_active = false;
        st->swipe_acc_x = 0;
        st->swipe_acc_y = 0;
    }
    return false;
}

const char *koleos_remote_action_label(const koleos_remote_action_t *act)
{
    if (act == NULL) {
        return "NONE";
    }
    switch (act->type) {
    case KOLEOS_REMOTE_ACT_NEXT_PAGE:
        return "NEXT_PAGE";
    case KOLEOS_REMOTE_ACT_PREV_PAGE:
        return "PREV_PAGE";
    case KOLEOS_REMOTE_ACT_HOME_P1:
        return "HOME_P1";
    case KOLEOS_REMOTE_ACT_GOTO_PAGE:
        return "GOTO_PAGE";
    case KOLEOS_REMOTE_ACT_DIAL_CW:
        return "DIAL_CW";
    case KOLEOS_REMOTE_ACT_DIAL_CCW:
        return "DIAL_CCW";
    case KOLEOS_REMOTE_ACT_CLICK:
        return "CLICK";
    case KOLEOS_REMOTE_ACT_LONG_PRESS:
        return "LONG_PRESS";
    case KOLEOS_REMOTE_ACT_NONE:
    default:
        return "NONE";
    }
}
