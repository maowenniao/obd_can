#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_HID_MAX_REPORTS      8u
#define KOLEOS_HID_MAX_BIT_USAGES   32u
#define KOLEOS_HID_MAX_ARRAY_SLOTS  6u

#define KOLEOS_REMOTE_LONG_PRESS_MS     650u
#define KOLEOS_REMOTE_DEBOUNCE_MS       100u
#define KOLEOS_REMOTE_SWIPE_THRESH_REL  24
#define KOLEOS_REMOTE_SWIPE_TIMEOUT_MS  350u
#define KOLEOS_REMOTE_SWIPE_COOLDOWN_MS 320u

typedef enum {
    KOLEOS_REMOTE_ACT_NONE = 0,
    KOLEOS_REMOTE_ACT_NEXT_PAGE,
    KOLEOS_REMOTE_ACT_PREV_PAGE,
    KOLEOS_REMOTE_ACT_HOME_P1,
    KOLEOS_REMOTE_ACT_GOTO_PAGE,
} koleos_remote_act_type_t;

typedef struct {
    koleos_remote_act_type_t type;
    uint8_t page_idx; /* 0..7 when type == KOLEOS_REMOTE_ACT_GOTO_PAGE */
} koleos_remote_action_t;

typedef enum {
    KOLEOS_HID_KIND_NONE = 0,
    KOLEOS_HID_KIND_CONSUMER,
    KOLEOS_HID_KIND_KEYBOARD,
    KOLEOS_HID_KIND_MOUSE_REL,
    KOLEOS_HID_KIND_DIGITIZER_ABS,
} koleos_hid_kind_t;

typedef struct {
    uint8_t report_id;
    koleos_hid_kind_t kind;
    uint16_t total_bits;

    /* Consumer Control (bitfield + array) */
    bool consumer_is_bitfield;
    uint16_t consumer_bit_start;
    uint8_t consumer_bit_count;
    uint16_t consumer_bit_usages[KOLEOS_HID_MAX_BIT_USAGES];
    uint16_t consumer_arr_bit_off;
    uint8_t consumer_arr_elem_bits;
    uint8_t consumer_arr_count;

    /* Keyboard (key array or bitfield) */
    bool kb_is_bitfield;
    uint16_t kb_arr_bit_off;
    uint8_t kb_arr_count;
    uint16_t kb_bit_start;
    uint8_t kb_bit_count;
    uint8_t kb_bit_usages[KOLEOS_HID_MAX_BIT_USAGES];

    /* Relative Mouse */
    bool mouse_has_x;
    bool mouse_has_y;
    bool mouse_has_wheel;
    uint16_t mouse_btn_bit_off;
    uint8_t mouse_btn_count;
    uint16_t mouse_x_bit_off;
    uint8_t mouse_x_bits;
    uint16_t mouse_y_bit_off;
    uint8_t mouse_y_bits;
    uint16_t mouse_w_bit_off;
    uint8_t mouse_w_bits;

    /* Digitizer / Touch Screen Swipe (used by some phone/TikTok rings) */
    bool dig_has_tip;
    bool dig_has_x;
    bool dig_has_y;
    uint16_t dig_tip_bit_off;
    uint16_t dig_x_bit_off;
    uint8_t dig_x_bits;
    int32_t dig_x_min;
    int32_t dig_x_max;
    uint16_t dig_y_bit_off;
    uint8_t dig_y_bits;
    int32_t dig_y_min;
    int32_t dig_y_max;
} koleos_hid_report_entry_t;

typedef struct {
    bool valid;
    uint8_t count;
    koleos_hid_report_entry_t entries[KOLEOS_HID_MAX_REPORTS];
} koleos_hid_map_t;

typedef struct {
    koleos_remote_action_t held_act;
    uint32_t press_ms;
    bool hold_armed;
    bool long_fired;
    uint32_t last_emit_ms;

    /* Mouse relative swipe accumulator */
    bool swipe_active;
    uint32_t swipe_start_ms;
    int32_t swipe_acc_x;
    int32_t swipe_acc_y;
    uint32_t last_swipe_emit_ms;

    /* Digitizer absolute touch swipe tracker */
    bool touch_down;
    int32_t touch_start_x;
    int32_t touch_start_y;
    int32_t touch_last_x;
    int32_t touch_last_y;
} koleos_remote_state_t;

void koleos_remote_init(koleos_remote_state_t *st);

/* Parses text or JSON BLE GATT RX remote commands ("NEXT", "PREV", "HOME",
 * "P1".."P8", "PAGE:3", {"page":"next"}, {"page":4}, etc.).
 * Returns true if recognized as a page command (does not overlap with TL tokens). */
bool koleos_remote_parse_rx_cmd(const uint8_t *data, size_t len, koleos_remote_action_t *out);

/* Parses a USB/BLE HID Report Map descriptor (UUID 0x2A4B) into typed report layouts. */
bool koleos_hid_parse_report_map(const uint8_t *desc, size_t len, koleos_hid_map_t *out);

/* Decodes a single HID Input Report notification payload (HIDS 0x2A4D, no Report ID byte
 * prepended; pass report_id from descriptor 0x2908 or 0 if unnumbered) and advances state. */
bool koleos_remote_on_hid_report(koleos_remote_state_t *st, const koleos_hid_map_t *map,
                                 uint8_t report_id, const uint8_t *data, size_t len,
                                 uint32_t now_ms, koleos_remote_action_t *out_act);

/* Periodic tick (call every ~30 ms from UI loop) to emit long-press HOME_P1 when held. */
bool koleos_remote_tick(koleos_remote_state_t *st, uint32_t now_ms,
                        koleos_remote_action_t *out_act);

const char *koleos_remote_action_label(const koleos_remote_action_t *act);

#ifdef __cplusplus
}
#endif
