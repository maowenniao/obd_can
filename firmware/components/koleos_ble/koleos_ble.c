#include "koleos_ble.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "sdkconfig.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "koleos_ble";

#define BLE_LOG_CAP 4096u
static char *s_ble_log;
static size_t s_ble_log_head;
static size_t s_ble_log_len;
static SemaphoreHandle_t s_log_mux;

static uint32_t now_ms_u32(void);

static void ble_log_append_raw(const char *msg, size_t len)
{
    if (s_ble_log == NULL || s_log_mux == NULL || msg == NULL || len == 0u) {
        return;
    }
    if (xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(10)) != pdTRUE) {
        return;
    }
    for (size_t i = 0u; i < len; ++i) {
        size_t pos;
        if (s_ble_log_len < BLE_LOG_CAP) {
            pos = (s_ble_log_head + s_ble_log_len) % BLE_LOG_CAP;
            s_ble_log_len++;
        } else {
            pos = s_ble_log_head;
            s_ble_log_head = (s_ble_log_head + 1u) % BLE_LOG_CAP;
        }
        s_ble_log[pos] = msg[i];
    }
    xSemaphoreGive(s_log_mux);
}

static void ble_log_appendf(const char *fmt, ...)
{
    char tmp[224];
    uint32_t ms = now_ms_u32();
    int p = snprintf(tmp, sizeof(tmp), "[%u.%us] ",
                     (unsigned)(ms / 1000u), (unsigned)((ms % 1000u) / 100u));
    if (p < 0) {
        return;
    }
    size_t pos = ((size_t)p < sizeof(tmp) - 2u) ? (size_t)p : (sizeof(tmp) - 2u);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp + pos, sizeof(tmp) - pos - 1u, fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t avail = sizeof(tmp) - pos - 1u;
        pos += ((size_t)n < avail) ? (size_t)n : avail;
    }
    tmp[pos++] = '\n';
    ble_log_append_raw(tmp, pos);
}

#define BLE_LOGI(fmt, ...) do { ESP_LOGI(TAG, fmt, ##__VA_ARGS__); ble_log_appendf(fmt, ##__VA_ARGS__); } while (0)
#define BLE_LOGW(fmt, ...) do { ESP_LOGW(TAG, fmt, ##__VA_ARGS__); ble_log_appendf("W: " fmt, ##__VA_ARGS__); } while (0)
#define BLE_LOGE(fmt, ...) do { ESP_LOGE(TAG, fmt, ##__VA_ARGS__); ble_log_appendf("E: " fmt, ##__VA_ARGS__); } while (0)

void koleos_ble_get_log(char *out, size_t out_cap)
{
    if (out == NULL || out_cap == 0u) {
        return;
    }
    if (s_ble_log == NULL) {
        out[0] = '\0';
        return;
    }
    size_t max_copy = out_cap - 1u;
    size_t copied = 0u;
    if (s_log_mux == NULL || xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        out[0] = '\0';
        return;
    }
    size_t start_off = (s_ble_log_len > max_copy) ? (s_ble_log_len - max_copy) : 0u;
    size_t to_copy = s_ble_log_len - start_off;
    for (size_t i = 0u; i < to_copy; ++i) {
        out[i] = s_ble_log[(s_ble_log_head + start_off + i) % BLE_LOG_CAP];
    }
    copied = to_copy;
    xSemaphoreGive(s_log_mux);
    out[copied] = '\0';
    /* Drop partial leading line when truncated. */
    if (start_off > 0u) {
        char *nl = strchr(out, '\n');
        if (nl != NULL) {
            size_t rest = strlen(nl + 1);
            memmove(out, nl + 1, rest + 1u);
        }
    }
}

static _Atomic uint8_t s_dial_dbg_left;

void koleos_ble_clear_log(void)
{
    if (s_log_mux == NULL || xSemaphoreTake(s_log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return;
    }
    s_ble_log_head = 0u;
    s_ble_log_len = 0u;
    xSemaphoreGive(s_log_mux);
    atomic_store(&s_dial_dbg_left, 12u);
}

static SemaphoreHandle_t s_mux;
static koleos_tl_state_t s_tl;
static koleos_remote_state_t s_rem;
static _Atomic bool s_connected;
static _Atomic bool s_disconnect_pending;

#define REMOTE_Q_CAP 16u
static koleos_remote_action_t s_act_q[REMOTE_Q_CAP];
static uint8_t s_act_head;
static uint8_t s_act_tail;
static uint8_t s_act_cnt;

static void push_remote_action_locked(const koleos_remote_action_t *act)
{
    if (act == NULL || act->type == KOLEOS_REMOTE_ACT_NONE) {
        return;
    }
    if (s_act_cnt >= REMOTE_Q_CAP) {
        s_act_head = (uint8_t)((s_act_head + 1u) % REMOTE_Q_CAP);
        s_act_cnt--;
    }
    s_act_q[s_act_tail] = *act;
    s_act_tail = (uint8_t)((s_act_tail + 1u) % REMOTE_Q_CAP);
    s_act_cnt++;
}

static uint32_t now_ms_u32(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED

#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

/* Implemented by ESP-IDF NimBLE NVS store component */
void ble_store_config_init(void);

#define KOLEOS_BLE_DEVICE_NAME   "Koleos-HUD"
#define KOLEOS_BLE_NVS_NS        "koleos"
#define KOLEOS_BLE_PAIR_DEF_MS   60000u
#define KOLEOS_BLE_PAIR_MIN_RSSI (-75)

#define UUID16_HID_SVC           0x1812u
#define UUID16_HID_REPORT_MAP    0x2A4Bu
#define UUID16_HID_REPORT        0x2A4Du
#define UUID16_HID_BOOT_KB_IN    0x2A22u
#define UUID16_HID_BOOT_MOUSE_IN 0x2A33u
#define UUID16_GATT_CCCD         0x2902u
#define UUID16_HID_REPORT_REF    0x2908u

#define MAX_HID_CHRS             24u
#define MAX_REPORT_MAP_BYTES     2048u

typedef struct {
    uint16_t def_handle;
    uint16_t val_handle;
    uint16_t end_handle;
    uint16_t cccd_handle;
    uint16_t ref_handle;
    uint8_t props;
    uint8_t report_id;
    uint8_t report_type; /* 0=boot/unknown, 1=Input, 2=Output, 3=Feature */
    bool is_boot_kb;
    bool is_boot_mouse;
} hid_chr_slot_t;

typedef struct {
    uint8_t valid;
    uint8_t addr_type;
    uint8_t addr[6];
    char name[24];
} ble_remote_nvs_t;

/* Little-endian byte order for 128-bit UUIDs:
 * Service: 7a8c0001-4b3e-4d1a-9f5c-0b1d2e3f4a5b
 * RX Char: 7a8c0002-4b3e-4d1a-9f5c-0b1d2e3f4a5b
 * TX Char: 7a8c0003-4b3e-4d1a-9f5c-0b1d2e3f4a5b
 */
static const ble_uuid128_t s_svc_uuid =
    BLE_UUID128_INIT(0x5b, 0x4a, 0x3f, 0x2e, 0x1d, 0x0b, 0x5c, 0x9f,
                     0x1a, 0x4d, 0x3e, 0x4b, 0x01, 0x00, 0x8c, 0x7a);

static const ble_uuid128_t s_rx_uuid =
    BLE_UUID128_INIT(0x5b, 0x4a, 0x3f, 0x2e, 0x1d, 0x0b, 0x5c, 0x9f,
                     0x1a, 0x4d, 0x3e, 0x4b, 0x02, 0x00, 0x8c, 0x7a);

static const ble_uuid128_t s_tx_uuid =
    BLE_UUID128_INIT(0x5b, 0x4a, 0x3f, 0x2e, 0x1d, 0x0b, 0x5c, 0x9f,
                     0x1a, 0x4d, 0x3e, 0x4b, 0x03, 0x00, 0x8c, 0x7a);

static const ble_uuid16_t s_hid_svc_uuid = BLE_UUID16_INIT(UUID16_HID_SVC);

static uint8_t s_own_addr_type;
static uint16_t s_tl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_tx_val_handle;
static _Atomic bool s_inited;

/* Central HID remote state (owned mainly by NimBLE host task + protected by s_mux for reads) */
static koleos_ble_remote_state_t s_hid_state = KOLEOS_BLE_REM_UNPAIRED;
static uint16_t s_hid_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_has_bond;
static ble_addr_t s_bond_addr;
static char s_bond_name[24];
static char s_cand_name[24];
static int8_t s_last_rssi;
static uint32_t s_pair_deadline_ms;
static bool s_pair_window_active;
static _Atomic bool s_clear_bond_pending;
static _Atomic bool s_start_pair_pending;
static uint32_t s_start_pair_dur_ms;
static bool s_pending_del_addr_valid;
static ble_addr_t s_pending_del_addr;
static bool s_pending_cancel_conn;

#define MAX_SEEN_DEVS 16u
static uint8_t s_seen_macs[MAX_SEEN_DEVS][6];
static uint8_t s_seen_flags[MAX_SEEN_DEVS]; /* bit0=named, bit1=hid */
static uint8_t s_seen_cnt;
static uint8_t s_raw_log_left;

static void reset_seen_devs(void)
{
    memset(s_seen_macs, 0, sizeof(s_seen_macs));
    memset(s_seen_flags, 0, sizeof(s_seen_flags));
    s_seen_cnt = 0u;
}

static bool should_log_seen_dev(const uint8_t addr[6], bool has_name, bool is_hid)
{
    uint8_t flags = (uint8_t)((has_name ? 1u : 0u) | (is_hid ? 2u : 0u));
    for (uint8_t i = 0u; i < s_seen_cnt; ++i) {
        if (memcmp(s_seen_macs[i], addr, 6u) == 0) {
            if ((flags & (uint8_t)(~s_seen_flags[i])) != 0u) {
                s_seen_flags[i] |= flags;
                return true;
            }
            return false;
        }
    }
    if (s_seen_cnt >= MAX_SEEN_DEVS) {
        return false;
    }
    memcpy(s_seen_macs[s_seen_cnt], addr, 6u);
    s_seen_flags[s_seen_cnt] = flags;
    s_seen_cnt++;
    return true;
}

static void fmt_hex_preview(const uint8_t *buf, size_t len, char *out, size_t out_cap)
{
    size_t pos = 0u;
    size_t show = (len > 8u) ? 8u : len;
    if (out_cap == 0u) {
        return;
    }
    out[0] = '\0';
    for (size_t i = 0u; i < show && pos + 4u < out_cap; ++i) {
        int n = snprintf(out + pos, out_cap - pos, "%s%02x", (i > 0u) ? " " : "", (unsigned)buf[i]);
        if (n > 0) {
            pos += (size_t)n;
        }
    }
}

static uint16_t s_hid_svc_start;
static uint16_t s_hid_svc_end;
static uint16_t s_report_map_handle;
static uint8_t s_map_buf[MAX_REPORT_MAP_BYTES];
static uint16_t s_map_len;
static uint16_t s_map_total;
static uint8_t s_hid_chr_cnt;
static hid_chr_slot_t s_hid_chrs[MAX_HID_CHRS];
static uint8_t s_disc_idx;
static bool s_hid_encrypted;
static bool s_need_enc_retry;
static bool s_disc_in_progress;
static koleos_hid_map_t s_hid_map;
static uint16_t s_haptic_val_handle;
static uint8_t s_haptic_props;
static _Atomic int s_pending_haptic;
static uint16_t s_dial_cpr;
static uint16_t s_dial_step_deg = 15u;
static _Atomic bool s_dial_cfg_dirty;

static void start_advertising(void);
static void start_hid_scan(void);
static void hid_begin_discovery(uint16_t conn_handle);
static int central_gap_event_cb(struct ble_gap_event *event, void *arg);

static void load_bond_nvs(void)
{
    nvs_handle_t h = 0;
    ble_remote_nvs_t rec;
    memset(&rec, 0, sizeof(rec));
    if (nvs_open(KOLEOS_BLE_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(rec);
        if (nvs_get_blob(h, "ble_rem", &rec, &len) == ESP_OK && len == sizeof(rec) && rec.valid == 1u) {
            s_has_bond = true;
            s_bond_addr.type = rec.addr_type;
            memcpy(s_bond_addr.val, rec.addr, 6u);
            memcpy(s_bond_name, rec.name, sizeof(s_bond_name));
            s_bond_name[sizeof(s_bond_name) - 1u] = '\0';
            BLE_LOGI("Loaded bonded remote: %s (%02x:%02x:%02x:%02x:%02x:%02x)",
                     s_bond_name[0] ? s_bond_name : "HID",
                     rec.addr[5], rec.addr[4], rec.addr[3], rec.addr[2], rec.addr[1], rec.addr[0]);
        }
        nvs_close(h);
    }
}

static void save_bond_nvs(const ble_addr_t *addr, const char *name)
{
    ble_remote_nvs_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.valid = 1u;
    rec.addr_type = addr->type;
    memcpy(rec.addr, addr->val, 6u);
    if (name != NULL && name[0] != '\0') {
        snprintf(rec.name, sizeof(rec.name), "%s", name);
    } else {
        snprintf(rec.name, sizeof(rec.name), "BLE-HID");
    }

    nvs_handle_t h = 0;
    if (nvs_open(KOLEOS_BLE_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_blob(h, "ble_rem", &rec, sizeof(rec)) == ESP_OK) {
            (void)nvs_commit(h);
        }
        nvs_close(h);
    }
}

static void erase_bond_nvs(void)
{
    nvs_handle_t h = 0;
    if (nvs_open(KOLEOS_BLE_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_key(h, "ble_rem");
        (void)nvs_commit(h);
        nvs_close(h);
    }
}

static void load_dial_cfg_nvs(void)
{
    nvs_handle_t h = 0;
    uint32_t packed = 0u;
    if (nvs_open(KOLEOS_BLE_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u32(h, "dial_cfg", &packed) == ESP_OK) {
            uint16_t cpr = (uint16_t)(packed & 0xFFFFu);
            uint16_t deg = (uint16_t)((packed >> 16u) & 0xFFFFu);
            if (cpr != 0u && cpr < 12u) {
                cpr = 12u;
            } else if (cpr > 36000u) {
                cpr = 36000u;
            }
            if (deg == 0u) {
                deg = 15u;
            } else if (deg > 180u) {
                deg = 180u;
            }
            s_dial_cpr = cpr;
            s_dial_step_deg = deg;
        }
        nvs_close(h);
    }
}

static void save_dial_cfg_nvs(uint16_t cpr, uint16_t deg)
{
    nvs_handle_t h = 0;
    uint32_t packed = (uint32_t)cpr | ((uint32_t)deg << 16u);
    if (nvs_open(KOLEOS_BLE_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_u32(h, "dial_cfg", packed) == ESP_OK) {
            (void)nvs_commit(h);
        }
        nvs_close(h);
    }
}

static uint16_t uuid_u16(const ble_uuid_t *u)
{
    return (u != NULL && u->type == BLE_UUID_TYPE_16) ? ble_uuid_u16(u) : 0u;
}

static bool att_err_needs_sec(uint16_t status)
{
    if (status < BLE_HS_ERR_ATT_BASE) {
        return false;
    }
    uint16_t att = (uint16_t)(status - BLE_HS_ERR_ATT_BASE);
    return att == BLE_ATT_ERR_INSUFFICIENT_AUTHEN ||
           att == BLE_ATT_ERR_INSUFFICIENT_AUTHOR ||
           att == BLE_ATT_ERR_INSUFFICIENT_KEY_SZ ||
           att == BLE_ATT_ERR_INSUFFICIENT_ENC;
}

static void hid_reset_session_locked(void)
{
    s_hid_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_hid_svc_start = 0u;
    s_hid_svc_end = 0u;
    s_report_map_handle = 0u;
    s_hid_chr_cnt = 0u;
    s_disc_idx = 0u;
    s_hid_encrypted = false;
    s_need_enc_retry = false;
    s_disc_in_progress = false;
    s_haptic_val_handle = 0u;
    s_haptic_props = 0u;
    atomic_store(&s_pending_haptic, (int)KOLEOS_HAPTIC_NONE);
    memset(s_hid_chrs, 0, sizeof(s_hid_chrs));
    memset(&s_hid_map, 0, sizeof(s_hid_map));
    koleos_remote_init(&s_rem);
    koleos_remote_set_dial_cfg(&s_rem, s_dial_cpr, s_dial_step_deg);
    if (s_pair_window_active) {
        s_hid_state = KOLEOS_BLE_REM_PAIRING;
    } else if (s_has_bond) {
        s_hid_state = KOLEOS_BLE_REM_SEARCHING;
    } else {
        s_hid_state = KOLEOS_BLE_REM_UNPAIRED;
    }
}

/* ==================== Peripheral (Phone Traffic Light & GATT RX) ==================== */

static int gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t buf[128];
        uint16_t rx_len = 0;
        int rc = ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf) - 1u, &rx_len);
        if (rc != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        buf[rx_len] = '\0';

        koleos_remote_action_t ract;
        if (koleos_remote_parse_rx_cmd(buf, rx_len, &ract)) {
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
                push_remote_action_locked(&ract);
                xSemaphoreGive(s_mux);
                ESP_LOGI(TAG, "BLE RX page cmd: %s (%u)",
                         koleos_remote_action_label(&ract), (unsigned)ract.page_idx + 1u);
                return 0;
            }
            return BLE_ATT_ERR_UNLIKELY;
        }

        koleos_tl_packet_t pkt;
        if (koleos_tl_parse_packet(buf, rx_len, &pkt)) {
            uint32_t t = now_ms_u32();
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
                koleos_tl_apply_packet(&s_tl, &pkt, t);
                xSemaphoreGive(s_mux);
                return 0;
            }
            ESP_LOGW(TAG, "BLE write mutex timeout");
            return BLE_ATT_ERR_UNLIKELY;
        }
        ESP_LOGW(TAG, "Ignored invalid BLE packet (%u bytes)", (unsigned)rx_len);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char status[64];
        koleos_tl_view_t view;
        memset(&view, 0, sizeof(view));
        if (s_mux == NULL || xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) != pdTRUE) {
            ESP_LOGW(TAG, "BLE read mutex timeout");
            return BLE_ATT_ERR_UNLIKELY;
        }
        koleos_tl_tick(&s_tl, now_ms_u32(), false, atomic_load(&s_connected), &view);
        xSemaphoreGive(s_mux);
        int n = snprintf(status, sizeof(status), "%s:%u",
                         koleos_tl_phase_label(view.phase),
                         (unsigned)view.remaining_sec);
        if (n < 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        int rc = os_mbuf_append(ctxt->om, status, (uint16_t)n);
        return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_rx_uuid.u,
                .access_cb = gatt_access_cb,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &s_tx_uuid.u,
                .access_cb = gatt_access_cb,
                .val_handle = &s_tx_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            {0},
        },
    },
    {0},
};

static int periph_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_tl_conn_handle = event->connect.conn_handle;
            atomic_store(&s_disconnect_pending, false);
            atomic_store(&s_connected, true);
            BLE_LOGI("Phone BLE connected (handle=%u)", (unsigned)s_tl_conn_handle);
        } else {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        s_tl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        atomic_store(&s_connected, false);
        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
            atomic_store(&s_disconnect_pending, false);
            koleos_tl_on_disconnect(&s_tl);
            xSemaphoreGive(s_mux);
        } else {
            atomic_store(&s_disconnect_pending, true);
            BLE_LOGW("BLE disconnect cleanup deferred");
        }
        BLE_LOGI("Phone BLE disconnected; resuming adv");
        start_advertising();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_advertising();
        return 0;

    default:
        return 0;
    }
}

static void start_advertising(void)
{
    if (!atomic_load(&s_inited)) {
        return;
    }
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params adv_params;
    const char *name = ble_svc_gap_device_name();

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.name = (uint8_t *)name;
    fields.name_len = (uint8_t)strlen(name);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_gap_adv_set_fields failed: %d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp_fields;
    memset(&rsp_fields, 0, sizeof(rsp_fields));
    rsp_fields.uuids128 = (ble_uuid128_t *)&s_svc_uuid;
    rsp_fields.num_uuids128 = 1;
    rsp_fields.uuids128_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_gap_adv_rsp_set_fields failed: %d", rc);
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, periph_gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "ble_gap_adv_start failed: %d", rc);
    }
}

/* ==================== Central (BLE 5.3 HID Remote Client) ==================== */

static void hid_subscribe_next(uint16_t conn_handle);
static void hid_read_next_ref(uint16_t conn_handle);
static void hid_disc_next_dsc(uint16_t conn_handle);

static int on_hid_cccd_write_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                                struct ble_gatt_attr *attr, void *arg)
{
    (void)attr;
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status != 0) {
        BLE_LOGW("HID CCCD write status=%d (slot=%u)", error->status, (unsigned)s_disc_idx);
        if (att_err_needs_sec((uint16_t)error->status) && !s_hid_encrypted) {
            s_need_enc_retry = true;
            (void)ble_gap_security_initiate(conn_handle);
            return 0;
        }
    }
    s_disc_idx++;
    hid_subscribe_next(conn_handle);
    return 0;
}

static void hid_subscribe_next(uint16_t conn_handle)
{
    while (s_disc_idx < s_hid_chr_cnt) {
        hid_chr_slot_t *sl = &s_hid_chrs[s_disc_idx];
        bool is_input = (sl->report_type == 1u) || sl->is_boot_kb || sl->is_boot_mouse ||
                        (sl->ref_handle == 0u);
        if (is_input && sl->cccd_handle != 0u &&
            (sl->props & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE)) != 0u) {
            uint8_t val[2] = {
                (sl->props & BLE_GATT_CHR_PROP_NOTIFY) ? 0x01u : 0x02u,
                0x00u,
            };
            int rc = ble_gattc_write_flat(conn_handle, sl->cccd_handle, val, sizeof(val),
                                          on_hid_cccd_write_cb, NULL);
            if (rc == 0) {
                return;
            }
            BLE_LOGW("ble_gattc_write_flat CCCD failed: %d", rc);
        }
        s_disc_idx++;
    }

    /* Locate Surface Dial Haptic Output report (report_type == 2) if advertised. */
    uint16_t hap_handle = 0u;
    uint8_t hap_props = 0u;
    if (s_hid_map.has_haptic_out) {
        for (uint8_t i = 0u; i < s_hid_chr_cnt; ++i) {
            hid_chr_slot_t *sl = &s_hid_chrs[i];
            if (sl->report_type == 2u &&
                (sl->props & (BLE_GATT_CHR_PROP_WRITE_NO_RSP | BLE_GATT_CHR_PROP_WRITE)) != 0u &&
                (sl->report_id == s_hid_map.haptic_report_id || s_hid_map.haptic_report_id == 0u)) {
                hap_handle = sl->val_handle;
                hap_props = sl->props;
                break;
            }
        }
        if (hap_handle == 0u) {
            for (uint8_t i = 0u; i < s_hid_chr_cnt; ++i) {
                hid_chr_slot_t *sl = &s_hid_chrs[i];
                if (sl->report_type == 2u &&
                    (sl->props & (BLE_GATT_CHR_PROP_WRITE_NO_RSP | BLE_GATT_CHR_PROP_WRITE)) != 0u) {
                    hap_handle = sl->val_handle;
                    hap_props = sl->props;
                    break;
                }
            }
        }
    }
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_haptic_val_handle = hap_handle;
        s_haptic_props = hap_props;
        xSemaphoreGive(s_mux);
    }
    if (hap_handle != 0u) {
        BLE_LOGI("HID Haptic Out: val=%u id=%u props=0x%02x",
                 (unsigned)hap_handle, (unsigned)s_hid_map.haptic_report_id, (unsigned)hap_props);
    }

    s_disc_in_progress = false;
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        char bond_name_local[sizeof(s_bond_name)] = {0};
        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
            s_has_bond = true;
            s_bond_addr = desc.peer_id_addr;
            if (s_cand_name[0] != '\0') {
                snprintf(s_bond_name, sizeof(s_bond_name), "%s", s_cand_name);
            } else if (s_bond_name[0] == '\0') {
                snprintf(s_bond_name, sizeof(s_bond_name), "BLE-HID");
            }
            snprintf(bond_name_local, sizeof(bond_name_local), "%s", s_bond_name);
            s_pair_window_active = false;
            s_hid_state = KOLEOS_BLE_REM_READY;
            xSemaphoreGive(s_mux);
        }
        save_bond_nvs(&desc.peer_id_addr, bond_name_local);
        BLE_LOGI("HID READY (%s, chrs=%u, map=%u)",
                 bond_name_local[0] ? bond_name_local : "BLE-HID",
                 (unsigned)s_hid_chr_cnt, (unsigned)s_hid_map.count);
    } else if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_hid_state = KOLEOS_BLE_REM_READY;
        s_pair_window_active = false;
        xSemaphoreGive(s_mux);
    }
}

static int on_hid_ref_read_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                              struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status == 0 && attr != NULL && attr->om != NULL) {
        uint8_t ref[4];
        uint16_t flen = 0;
        if (ble_hs_mbuf_to_flat(attr->om, ref, sizeof(ref), &flen) == 0 && flen >= 2u) {
            if (s_disc_idx < s_hid_chr_cnt) {
                s_hid_chrs[s_disc_idx].report_id = ref[0];
                s_hid_chrs[s_disc_idx].report_type = ref[1];
                ESP_LOGI(TAG, "HID Report slot %u: val=%u id=%u type=%u",
                         (unsigned)s_disc_idx,
                         (unsigned)s_hid_chrs[s_disc_idx].val_handle,
                         (unsigned)ref[0], (unsigned)ref[1]);
            }
        }
    } else if (att_err_needs_sec((uint16_t)error->status) && !s_hid_encrypted) {
        s_need_enc_retry = true;
        (void)ble_gap_security_initiate(conn_handle);
        return 0;
    }
    s_disc_idx++;
    hid_read_next_ref(conn_handle);
    return 0;
}

static void hid_read_next_ref(uint16_t conn_handle)
{
    while (s_disc_idx < s_hid_chr_cnt) {
        hid_chr_slot_t *sl = &s_hid_chrs[s_disc_idx];
        if (sl->ref_handle != 0u) {
            int rc = ble_gattc_read(conn_handle, sl->ref_handle, on_hid_ref_read_cb, NULL);
            if (rc == 0) {
                return;
            }
        }
        s_disc_idx++;
    }
    s_disc_idx = 0u;
    hid_subscribe_next(conn_handle);
}

static int on_hid_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                         uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle;
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status == 0 && dsc != NULL && s_disc_idx < s_hid_chr_cnt) {
        uint16_t u16 = uuid_u16(&dsc->uuid.u);
        if (u16 == UUID16_GATT_CCCD) {
            s_hid_chrs[s_disc_idx].cccd_handle = dsc->handle;
        } else if (u16 == UUID16_HID_REPORT_REF) {
            s_hid_chrs[s_disc_idx].ref_handle = dsc->handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE) {
        s_disc_idx++;
        hid_disc_next_dsc(conn_handle);
        return 0;
    }
    if (att_err_needs_sec((uint16_t)error->status) && !s_hid_encrypted) {
        s_need_enc_retry = true;
        (void)ble_gap_security_initiate(conn_handle);
        return 0;
    }
    s_disc_idx++;
    hid_disc_next_dsc(conn_handle);
    return 0;
}

static void hid_disc_next_dsc(uint16_t conn_handle)
{
    while (s_disc_idx < s_hid_chr_cnt) {
        hid_chr_slot_t *sl = &s_hid_chrs[s_disc_idx];
        if (sl->val_handle < sl->end_handle) {
            int rc = ble_gattc_disc_all_dscs(conn_handle, sl->val_handle, sl->end_handle,
                                             on_hid_dsc_cb, NULL);
            if (rc == 0) {
                return;
            }
        }
        s_disc_idx++;
    }
    s_disc_idx = 0u;
    hid_read_next_ref(conn_handle);
}

static int on_hid_report_map_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                                struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status == 0 && attr != NULL && attr->om != NULL) {
        uint16_t off = attr->offset;
        uint16_t clen = OS_MBUF_PKTLEN(attr->om);
        if ((uint32_t)off + (uint32_t)clen > (uint32_t)s_map_total) {
            s_map_total = ((uint32_t)off + (uint32_t)clen > 0xFFFFu)
                              ? 0xFFFFu
                              : (uint16_t)(off + clen);
        }
        if (off < sizeof(s_map_buf) && clen > 0u) {
            uint16_t copy_len = (uint16_t)(sizeof(s_map_buf) - off);
            if (clen < copy_len) {
                copy_len = clen;
            }
            if (os_mbuf_copydata(attr->om, 0, copy_len, s_map_buf + off) == 0) {
                uint16_t end = (uint16_t)(off + copy_len);
                if (end > s_map_len) {
                    s_map_len = end;
                }
            }
        }
        return 0;
    }

    if (att_err_needs_sec((uint16_t)error->status) && !s_hid_encrypted) {
        s_need_enc_retry = true;
        (void)ble_gap_security_initiate(conn_handle);
        return 0;
    }

    bool done_ok = (error->status == BLE_HS_EDONE) ||
                   (error->status == (BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INVALID_OFFSET) &&
                    s_map_len > 0u);
    if (done_ok && s_map_len > 0u) {
        uint8_t map_cnt = 0u;
        bool has_hap = false;
        uint8_t hap_rid = 0u;
        typedef struct {
            uint8_t rid;
            uint8_t kind;
            uint8_t has_btn;
            uint16_t btn_off;
            uint8_t has_dial;
            uint16_t dial_off;
            uint8_t dial_bits;
            int32_t dial_min;
            int32_t dial_max;
        } map_dbg_t;
        map_dbg_t dbg[6];
        memset(dbg, 0, sizeof(dbg));

        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
            (void)koleos_hid_parse_report_map(s_map_buf, s_map_len, &s_hid_map);
            map_cnt = s_hid_map.count;
            has_hap = s_hid_map.has_haptic_out;
            hap_rid = s_hid_map.haptic_report_id;
            for (uint8_t i = 0u; i < map_cnt && i < 6u; ++i) {
                const koleos_hid_report_entry_t *e = &s_hid_map.entries[i];
                dbg[i].rid = e->report_id;
                dbg[i].kind = (uint8_t)e->kind;
                dbg[i].has_btn = e->radial_has_btn ? 1u : 0u;
                dbg[i].btn_off = e->radial_btn_bit_off;
                dbg[i].has_dial = e->radial_has_dial ? 1u : 0u;
                dbg[i].dial_off = e->radial_dial_bit_off;
                dbg[i].dial_bits = e->radial_dial_bits;
                dbg[i].dial_min = e->radial_dial_min;
                dbg[i].dial_max = e->radial_dial_max;
            }
            xSemaphoreGive(s_mux);
        }
        BLE_LOGI("HID Report Map (%u/%u B -> %u entries, hap=%u rid=%u)",
                 (unsigned)s_map_len, (unsigned)s_map_total,
                 (unsigned)map_cnt, has_hap ? 1u : 0u, (unsigned)hap_rid);
        for (uint8_t i = 0u; i < map_cnt && i < 6u; ++i) {
            BLE_LOGI("MAP[%u] rid=%u k=%u btn=%u@%u dial=%u@%u(%ub) [%ld..%ld]",
                     (unsigned)i, (unsigned)dbg[i].rid, (unsigned)dbg[i].kind,
                     (unsigned)dbg[i].has_btn, (unsigned)dbg[i].btn_off,
                     (unsigned)dbg[i].has_dial, (unsigned)dbg[i].dial_off,
                     (unsigned)dbg[i].dial_bits,
                     (long)dbg[i].dial_min, (long)dbg[i].dial_max);
        }
    } else if (error->status != BLE_HS_EDONE) {
        BLE_LOGW("HID Report Map status=%d (len=%u)", error->status, (unsigned)s_map_len);
    }

    s_disc_idx = 0u;
    hid_disc_next_dsc(conn_handle);
    return 0;
}

static int on_hid_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                         const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status == 0 && chr != NULL) {
        /* Patch previous slot end_handle dynamically if it precedes this chr */
        if (s_hid_chr_cnt > 0u &&
            s_hid_chrs[s_hid_chr_cnt - 1u].end_handle >= chr->def_handle &&
            chr->def_handle > 1u) {
            /* Update any slots whose end_handle was still provisionally set to s_hid_svc_end
             * only if this chr is immediately after the last added slot. Wait: since non-report
             * chrs may appear between report slots, cap the previous slot right before chr->def_handle! */
            if (s_hid_chrs[s_hid_chr_cnt - 1u].end_handle == s_hid_svc_end) {
                s_hid_chrs[s_hid_chr_cnt - 1u].end_handle = (uint16_t)(chr->def_handle - 1u);
            }
        }
        uint16_t u16 = uuid_u16(&chr->uuid.u);
        if (u16 == UUID16_HID_REPORT_MAP) {
            s_report_map_handle = chr->val_handle;
        } else if ((u16 == UUID16_HID_REPORT || u16 == UUID16_HID_BOOT_KB_IN ||
                    u16 == UUID16_HID_BOOT_MOUSE_IN) &&
                   s_hid_chr_cnt < MAX_HID_CHRS) {
            hid_chr_slot_t *sl = &s_hid_chrs[s_hid_chr_cnt++];
            memset(sl, 0, sizeof(*sl));
            sl->def_handle = chr->def_handle;
            sl->val_handle = chr->val_handle;
            sl->end_handle = s_hid_svc_end;
            sl->props = chr->properties;
            sl->is_boot_kb = (u16 == UUID16_HID_BOOT_KB_IN);
            sl->is_boot_mouse = (u16 == UUID16_HID_BOOT_MOUSE_IN);
        }
        return 0;
    }

    if (error->status != BLE_HS_EDONE) {
        if (att_err_needs_sec((uint16_t)error->status) && !s_hid_encrypted) {
            s_need_enc_retry = true;
            (void)ble_gap_security_initiate(conn_handle);
            return 0;
        }
        BLE_LOGW("HID chr disc failed: %d", error->status);
        s_disc_in_progress = false;
        return 0;
    }

    if (s_hid_chr_cnt == 0u) {
        BLE_LOGW("No HID Report chrs on peer");
        s_disc_in_progress = false;
        return 0;
    }

    if (s_report_map_handle != 0u) {
        s_map_len = 0u;
        s_map_total = 0u;
        int rc = ble_gattc_read_long(conn_handle, s_report_map_handle, 0,
                                     on_hid_report_map_cb, NULL);
        if (rc == 0) {
            return 0;
        }
        BLE_LOGW("ble_gattc_read_long Report Map failed: %d", rc);
    }
    s_disc_idx = 0u;
    hid_disc_next_dsc(conn_handle);
    return 0;
}

static int on_hid_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                         const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (conn_handle != s_hid_conn_handle) {
        return 0;
    }
    if (error->status == 0 && svc != NULL) {
        s_hid_svc_start = svc->start_handle;
        s_hid_svc_end = svc->end_handle;
        return 0;
    }
    if (error->status == BLE_HS_EDONE) {
        if (s_hid_svc_start != 0u && s_hid_svc_end >= s_hid_svc_start) {
            int rc = ble_gattc_disc_all_chrs(conn_handle, s_hid_svc_start, s_hid_svc_end,
                                             on_hid_chr_cb, NULL);
            if (rc != 0) {
                BLE_LOGW("disc_all_chrs failed: %d", rc);
                s_disc_in_progress = false;
            }
        } else {
            BLE_LOGW("HID Svc 0x1812 not found on peer");
            s_disc_in_progress = false;
        }
        return 0;
    }
    BLE_LOGW("HID svc disc err=%d", error->status);
    s_disc_in_progress = false;
    return 0;
}

static void hid_begin_discovery(uint16_t conn_handle)
{
    if (s_disc_in_progress || conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    s_disc_in_progress = true;
    s_need_enc_retry = false;
    s_hid_svc_start = 0u;
    s_hid_svc_end = 0u;
    s_report_map_handle = 0u;
    s_map_len = 0u;
    s_map_total = 0u;
    s_hid_chr_cnt = 0u;
    s_disc_idx = 0u;
    memset(s_hid_chrs, 0, sizeof(s_hid_chrs));
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        memset(&s_hid_map, 0, sizeof(s_hid_map));
        xSemaphoreGive(s_mux);
    }

    int rc = ble_gattc_disc_svc_by_uuid(conn_handle, &s_hid_svc_uuid.u, on_hid_svc_cb, NULL);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_gattc_disc_svc_by_uuid failed: %d", rc);
        s_disc_in_progress = false;
    }
}

static bool adv_is_hid_remote(const struct ble_hs_adv_fields *fields)
{
    if (fields->uuids16 != NULL) {
        for (uint8_t i = 0u; i < fields->num_uuids16; ++i) {
            if (fields->uuids16[i].value == UUID16_HID_SVC) {
                return true;
            }
        }
    }
    if (fields->appearance_is_present &&
        ((fields->appearance >= 0x03C0u && fields->appearance <= 0x03C8u) ||
         fields->appearance == 0x0180u)) {
        return true;
    }
    if (fields->name != NULL && fields->name_len > 0u) {
        char name_buf[32];
        size_t n = (fields->name_len < sizeof(name_buf) - 1u) ? fields->name_len : (sizeof(name_buf) - 1u);
        memcpy(name_buf, fields->name, n);
        name_buf[n] = '\0';
        for (int i = 0; name_buf[i] != '\0'; i++) {
            if (name_buf[i] >= 'a' && name_buf[i] <= 'z') {
                name_buf[i] -= 32;
            }
        }
        if (strstr(name_buf, "REMOTE") != NULL ||
            strstr(name_buf, "SMART") != NULL ||
            strstr(name_buf, "HID") != NULL ||
            strstr(name_buf, "MEDIA") != NULL ||
            strstr(name_buf, "CTRL") != NULL ||
            strstr(name_buf, "KEY") != NULL ||
            strstr(name_buf, "DIAL") != NULL ||
            strstr(name_buf, "SURFACE") != NULL) {
            return true;
        }
    }
    return false;
}

static bool adv_name_matches_bond(const struct ble_hs_adv_fields *fields, const char *bond_name)
{
    if (bond_name == NULL || bond_name[0] == '\0' || fields->name == NULL || fields->name_len == 0u) {
        return false;
    }
    size_t blen = strlen(bond_name);
    return (fields->name_len == blen) && (memcmp(fields->name, bond_name, blen) == 0);
}

static int central_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        if (!atomic_load(&s_inited) || s_hid_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            return 0;
        }
        bool pair_mode = false;
        bool has_bond = false;
        ble_addr_t bond_addr;
        char bond_name[24] = {0};
        bool connecting = false;
        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
            if (s_pair_window_active && (int32_t)(now_ms_u32() - s_pair_deadline_ms) >= 0) {
                s_pair_window_active = false;
                if (s_hid_state == KOLEOS_BLE_REM_PAIRING) {
                    s_hid_state = s_has_bond ? KOLEOS_BLE_REM_SEARCHING : KOLEOS_BLE_REM_UNPAIRED;
                }
            }
            connecting = (s_hid_state == KOLEOS_BLE_REM_CONNECTING);
            pair_mode = s_pair_window_active;
            has_bond = s_has_bond;
            bond_addr = s_bond_addr;
            memcpy(bond_name, s_bond_name, sizeof(bond_name));
            xSemaphoreGive(s_mux);
        }

        if (connecting) {
            return 0;
        }

        if (!pair_mode && !has_bond) {
            (void)ble_gap_disc_cancel();
            return 0;
        }

        struct ble_hs_adv_fields fields;
        memset(&fields, 0, sizeof(fields));
        if (ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) != 0) {
            return 0;
        }

        bool is_hid = adv_is_hid_remote(&fields);
        bool match = false;
        if (pair_mode) {
            match = is_hid && (event->disc.rssi >= KOLEOS_BLE_PAIR_MIN_RSSI);
            bool has_name = (fields.name != NULL && fields.name_len > 0u);
            if (should_log_seen_dev(event->disc.addr.val, has_name, is_hid)) {
                char dname[24];
                if (has_name) {
                    size_t dn = (fields.name_len < sizeof(dname) - 1u)
                                    ? fields.name_len : (sizeof(dname) - 1u);
                    memcpy(dname, fields.name, dn);
                    dname[dn] = '\0';
                } else {
                    strcpy(dname, "-");
                }
                unsigned u0 = (fields.uuids16 != NULL && fields.num_uuids16 > 0u)
                                  ? (unsigned)fields.uuids16[0].value : 0u;
                unsigned app = fields.appearance_is_present ? (unsigned)fields.appearance : 0u;
                BLE_LOGI("ADV %02x:%02x:%02x:%02x rssi=%d name=%s u=0x%04x app=0x%04x hid=%d match=%d",
                         event->disc.addr.val[3], event->disc.addr.val[2],
                         event->disc.addr.val[1], event->disc.addr.val[0],
                         (int)event->disc.rssi, dname, u0, app,
                         is_hid ? 1 : 0, match ? 1 : 0);
            }
        } else if (has_bond) {
            if (ble_addr_cmp(&event->disc.addr, &bond_addr) == 0) {
                match = true;
            } else if (strcmp(bond_name, "BLE-HID") != 0 &&
                       adv_name_matches_bond(&fields, bond_name)) {
                match = true;
            }
        }
        if (!match) {
            return 0;
        }

        (void)ble_gap_disc_cancel();
        char cand_name_local[sizeof(s_cand_name)] = {0};
        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
            s_hid_state = KOLEOS_BLE_REM_CONNECTING;
            s_last_rssi = event->disc.rssi;
            if (fields.name != NULL && fields.name_len > 0u) {
                size_t n = fields.name_len;
                if (n >= sizeof(s_cand_name)) {
                    n = sizeof(s_cand_name) - 1u;
                }
                memcpy(s_cand_name, fields.name, n);
                s_cand_name[n] = '\0';
            } else {
                s_cand_name[0] = '\0';
            }
            snprintf(cand_name_local, sizeof(cand_name_local), "%s", s_cand_name);
            xSemaphoreGive(s_mux);
        }

        BLE_LOGI("Connecting HID (%s, rssi=%d)",
                 cand_name_local[0] ? cand_name_local : "HID", (int)event->disc.rssi);
        int rc = ble_gap_connect(s_own_addr_type, &event->disc.addr, 15000, NULL,
                                 central_gap_event_cb, NULL);
        if (rc != 0) {
            BLE_LOGW("ble_gap_connect failed: %d", rc);
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                hid_reset_session_locked();
                xSemaphoreGive(s_mux);
            }
            start_hid_scan();
        }
        return 0;
    }

    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (atomic_load(&s_inited) && s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
            bool keep_scanning = false;
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                if (s_pair_window_active && (int32_t)(now_ms_u32() - s_pair_deadline_ms) >= 0) {
                    s_pair_window_active = false;
                    s_hid_state = s_has_bond ? KOLEOS_BLE_REM_SEARCHING : KOLEOS_BLE_REM_UNPAIRED;
                }
                keep_scanning = s_pair_window_active || s_has_bond;
                xSemaphoreGive(s_mux);
            }
            if (keep_scanning) {
                start_hid_scan();
            }
        }
        return 0;

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
                s_hid_conn_handle = event->connect.conn_handle;
                s_hid_state = KOLEOS_BLE_REM_CONNECTING;
                s_hid_encrypted = false;
                s_need_enc_retry = false;
                s_disc_in_progress = false;
                koleos_remote_init(&s_rem);
                koleos_remote_set_dial_cfg(&s_rem, s_dial_cpr, s_dial_step_deg);
                xSemaphoreGive(s_mux);
            }
            s_raw_log_left = 10u;
            atomic_store(&s_dial_dbg_left, 16u);
            BLE_LOGI("HID connected (h=%u), sec+disc",
                     (unsigned)event->connect.conn_handle);
            (void)ble_gap_security_initiate(event->connect.conn_handle);
            hid_begin_discovery(event->connect.conn_handle);
        } else {
            BLE_LOGW("HID connect status=%d", event->connect.status);
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
                hid_reset_session_locked();
                xSemaphoreGive(s_mux);
            }
            start_hid_scan();
        }
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.conn_handle == s_hid_conn_handle) {
            BLE_LOGI("HID enc_change status=%d", event->enc_change.status);
            if (event->enc_change.status == 0) {
                s_hid_encrypted = true;
                if (s_need_enc_retry) {
                    s_disc_in_progress = false;
                    hid_begin_discovery(s_hid_conn_handle);
                }
            } else {
                struct ble_gap_conn_desc desc;
                if (ble_gap_conn_find(s_hid_conn_handle, &desc) == 0) {
                    (void)ble_store_util_delete_peer(&desc.peer_id_addr);
                }
            }
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            (void)ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.conn_handle == s_hid_conn_handle && event->notify_rx.om != NULL) {
            uint8_t buf[64];
            uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
            if (len > sizeof(buf)) {
                len = sizeof(buf);
            }
            if (len > 0u && os_mbuf_copydata(event->notify_rx.om, 0, len, buf) == 0) {
                uint8_t report_id = 0u;
                for (uint8_t i = 0u; i < s_hid_chr_cnt; ++i) {
                    if (s_hid_chrs[i].val_handle == event->notify_rx.attr_handle) {
                        report_id = s_hid_chrs[i].report_id;
                        break;
                    }
                }
                koleos_remote_action_t ract;
                bool got_act = false;
                bool log_raw = false;
                bool log_dial = false;
                int32_t dbg_acc = 0;
                uint8_t dbg_hd = 0u;
                uint16_t dbg_doff = 0u;
                uint8_t dbg_dbits = 0u;
                int32_t dbg_dmin = 0;
                int32_t dbg_dmax = 0;
                uint32_t t = now_ms_u32();
                if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                    if (koleos_remote_on_hid_report(&s_rem, &s_hid_map, report_id, buf, len, t, &ract)) {
                        push_remote_action_locked(&ract);
                        got_act = true;
                    } else if (s_raw_log_left > 0u) {
                        s_raw_log_left--;
                        log_raw = true;
                    } else if (len >= 3u && (buf[1] != 0u || buf[2] != 0u)) {
                        uint8_t left = atomic_load(&s_dial_dbg_left);
                        if (left > 0u) {
                            atomic_store(&s_dial_dbg_left, (uint8_t)(left - 1u));
                            log_dial = true;
                            dbg_acc = s_rem.radial_acc;
                            for (uint8_t mi = 0u; mi < s_hid_map.count; ++mi) {
                                if (s_hid_map.entries[mi].report_id == report_id) {
                                    dbg_hd = s_hid_map.entries[mi].radial_has_dial ? 1u : 0u;
                                    dbg_doff = s_hid_map.entries[mi].radial_dial_bit_off;
                                    dbg_dbits = s_hid_map.entries[mi].radial_dial_bits;
                                    dbg_dmin = s_hid_map.entries[mi].radial_dial_min;
                                    dbg_dmax = s_hid_map.entries[mi].radial_dial_max;
                                    break;
                                }
                            }
                        }
                    }
                    xSemaphoreGive(s_mux);
                }
                if (got_act) {
                    char hbuf[32];
                    fmt_hex_preview(buf, len, hbuf, sizeof(hbuf));
                    BLE_LOGI("ACT %s p=%u rid=%u [%s]",
                             koleos_remote_action_label(&ract),
                             (unsigned)ract.page_idx + 1u,
                             (unsigned)report_id,
                             hbuf);
                } else if (log_raw) {
                    char hbuf[32];
                    fmt_hex_preview(buf, len, hbuf, sizeof(hbuf));
                    BLE_LOGI("RAW rid=%u len=%u [%s]",
                             (unsigned)report_id, (unsigned)len, hbuf);
                } else if (log_dial) {
                    char hbuf[32];
                    fmt_hex_preview(buf, len, hbuf, sizeof(hbuf));
                    BLE_LOGI("DIAL rid=%u [%s] acc=%ld hd=%u@%u(%ub) [%ld..%ld]",
                             (unsigned)report_id, hbuf, (long)dbg_acc,
                             (unsigned)dbg_hd, (unsigned)dbg_doff, (unsigned)dbg_dbits,
                             (long)dbg_dmin, (long)dbg_dmax);
                }
            }
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        if (event->disconnect.conn.conn_handle == s_hid_conn_handle) {
            BLE_LOGI("HID disconnected (reason=%d)", event->disconnect.reason);
            if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
                hid_reset_session_locked();
                xSemaphoreGive(s_mux);
            }
            start_hid_scan();
        }
        return 0;

    default:
        return 0;
    }
}

static void start_hid_scan(void)
{
    if (!atomic_load(&s_inited)) {
        return;
    }
    bool should_scan = false;
    bool pair_mode = false;
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
            pair_mode = s_pair_window_active;
            should_scan = pair_mode || s_has_bond;
            if (pair_mode) {
                s_hid_state = KOLEOS_BLE_REM_PAIRING;
            } else if (s_has_bond) {
                s_hid_state = KOLEOS_BLE_REM_SEARCHING;
            } else {
                s_hid_state = KOLEOS_BLE_REM_UNPAIRED;
            }
        }
        xSemaphoreGive(s_mux);
    }
    if (!should_scan) {
        return;
    }

    struct ble_gap_disc_params dp;
    memset(&dp, 0, sizeof(dp));
    dp.passive = 0; /* Active scan so SCAN_RSP names + 0x1812 UUIDs arrive reliably */
    dp.filter_duplicates = 0;
    dp.itvl = 0x00A0u;   /* 100 ms interval (0.625 ms units) */
    dp.window = 0x0030u; /* 30 ms window (30% duty) to coexist with Wi-Fi SoftAP */

    int rc = ble_gap_disc(s_own_addr_type, pair_mode ? 15000 : BLE_HS_FOREVER,
                          &dp, central_gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY && rc != BLE_HS_EBUSY) {
        BLE_LOGW("ble_gap_disc failed: %d", rc);
    }
}

static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        BLE_LOGE("ble_hs_util_ensure_addr failed: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        BLE_LOGE("ble_hs_id_infer_auto failed: %d", rc);
        return;
    }
    start_advertising();
    start_hid_scan();
    BLE_LOGI("BLE ready (Periph=%s, Central=HID 0x1812)", KOLEOS_BLE_DEVICE_NAME);
}

static void ble_on_reset(int reason)
{
    BLE_LOGW("NimBLE host reset: reason=%d", reason);
}

static void nimble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

bool koleos_ble_init(void)
{
    if (atomic_load(&s_inited)) {
        return true;
    }
    if (s_ble_log == NULL) {
        /* Keep log buffer in Octal PSRAM so internal SRAM stays free for Wi-Fi SoftAP/BLE. */
        s_ble_log = (char *)heap_caps_calloc(1, BLE_LOG_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (s_log_mux == NULL) {
        s_log_mux = xSemaphoreCreateMutex();
    }
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
        if (s_mux == NULL) {
            return false;
        }
    }
    koleos_tl_init(&s_tl);
    koleos_remote_init(&s_rem);
    s_dial_cpr = 0u;
    s_dial_step_deg = 15u;
    atomic_store(&s_dial_cfg_dirty, false);
    s_act_head = 0u;
    s_act_tail = 0u;
    s_act_cnt = 0u;
    s_has_bond = false;
    s_pair_window_active = false;
    s_start_pair_dur_ms = KOLEOS_BLE_PAIR_DEF_MS;
    s_pending_del_addr_valid = false;
    s_pending_cancel_conn = false;
    memset(&s_pending_del_addr, 0, sizeof(s_pending_del_addr));
    memset(&s_bond_addr, 0, sizeof(s_bond_addr));
    memset(s_bond_name, 0, sizeof(s_bond_name));
    atomic_store(&s_clear_bond_pending, false);
    atomic_store(&s_start_pair_pending, false);
    load_bond_nvs();
    load_dial_cfg_nvs();
    koleos_remote_set_dial_cfg(&s_rem, s_dial_cpr, s_dial_step_deg);
    s_hid_state = s_has_bond ? KOLEOS_BLE_REM_SEARCHING : KOLEOS_BLE_REM_UNPAIRED;

    atomic_store(&s_connected, false);
    atomic_store(&s_disconnect_pending, false);

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_store_config_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_svc_gap_device_name_set(KOLEOS_BLE_DEVICE_NAME);
    if (rc != 0) {
        ESP_LOGW(TAG, "device_name_set failed: %d", rc);
    }
    rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_count_cfg failed: %d", rc);
        (void)nimble_port_deinit();
        return false;
    }
    rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_add_svcs failed: %d", rc);
        (void)nimble_port_deinit();
        return false;
    }

    atomic_store(&s_inited, true);
    nimble_port_freertos_init(nimble_host_task);
    return true;
}

void koleos_ble_stop(void)
{
    if (!atomic_exchange(&s_inited, false)) {
        return;
    }
    atomic_store(&s_connected, false);
    atomic_store(&s_disconnect_pending, false);
    atomic_store(&s_clear_bond_pending, false);
    atomic_store(&s_start_pair_pending, false);
    atomic_store(&s_pending_haptic, (int)KOLEOS_HAPTIC_NONE);
    (void)ble_gap_conn_cancel();
    (void)ble_gap_disc_cancel();
    (void)ble_gap_adv_stop();
    int rc = nimble_port_stop();
    if (rc != 0) {
        ESP_LOGW(TAG, "nimble_port_stop failed: %d", rc);
    }
}

void koleos_ble_start_pair(uint32_t duration_ms)
{
    if (!atomic_load(&s_inited)) {
        return;
    }
    /* Never issue NimBLE GAP commands directly from the LVGL PSRAM-stack task;
     * defer execution to koleos_ble_tick() on the internal-SRAM ui_task. */
    uint32_t dur = (duration_ms == 0u) ? KOLEOS_BLE_PAIR_DEF_MS : duration_ms;
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_pair_window_active = true;
        s_pair_deadline_ms = now_ms_u32() + dur;
        s_start_pair_dur_ms = dur;
        reset_seen_devs();
        if (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
            s_hid_state = KOLEOS_BLE_REM_PAIRING;
        }
        atomic_store(&s_start_pair_pending, true);
        xSemaphoreGive(s_mux);
    }
}

void koleos_ble_clear_bond(void)
{
    /* Never write NVS (erase_bond_nvs / ble_store_util_delete_peer) or call
     * NimBLE GAP APIs from the LVGL task whose stack lives in Octal PSRAM:
     * SPI flash writes disable cache and panic the ESP32-S3. Stage the clear
     * here and execute it safely in koleos_ble_tick() on ui_task. */
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_has_bond) {
            s_pending_del_addr = s_bond_addr;
            s_pending_del_addr_valid = true;
        }
        if (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE &&
            s_hid_state == KOLEOS_BLE_REM_CONNECTING) {
            s_pending_cancel_conn = true;
        }
        s_has_bond = false;
        s_pair_window_active = false;
        memset(&s_bond_addr, 0, sizeof(s_bond_addr));
        memset(s_bond_name, 0, sizeof(s_bond_name));
        if (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
            s_hid_state = KOLEOS_BLE_REM_UNPAIRED;
        }
        atomic_store(&s_start_pair_pending, false);
        atomic_store(&s_clear_bond_pending, true);
        xSemaphoreGive(s_mux);
    } else {
        /* Fallback if s_mux is temporarily contended: still ensure NVS is cleared. */
        atomic_store(&s_start_pair_pending, false);
        atomic_store(&s_clear_bond_pending, true);
    }
}

void koleos_ble_dial_haptic(koleos_haptic_kind_t kind)
{
    if (!atomic_load(&s_inited) || kind == KOLEOS_HAPTIC_NONE) {
        return;
    }
    atomic_store(&s_pending_haptic, (int)kind);
}

void koleos_ble_set_dial_cfg(uint16_t cpr, uint16_t step_deg)
{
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
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_dial_cpr = cpr;
        s_dial_step_deg = step_deg;
        koleos_remote_set_dial_cfg(&s_rem, cpr, step_deg);
        xSemaphoreGive(s_mux);
    } else {
        s_dial_cpr = cpr;
        s_dial_step_deg = step_deg;
    }
    atomic_store(&s_dial_cfg_dirty, true);
    int32_t eff_step = koleos_remote_calc_dial_step(cpr, step_deg, 65534);
    BLE_LOGI("DIAL cfg updated: cpr=%u deg=%u (step=%ld)",
             (unsigned)cpr, (unsigned)step_deg, (long)eff_step);
}

void koleos_ble_get_dial_cfg(uint16_t *cpr_out, uint16_t *step_deg_out)
{
    uint16_t cpr = 0u;
    uint16_t deg = 15u;
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        cpr = s_dial_cpr;
        deg = s_dial_step_deg;
        xSemaphoreGive(s_mux);
    } else {
        cpr = s_dial_cpr;
        deg = s_dial_step_deg;
    }
    if (cpr_out != NULL) {
        *cpr_out = cpr;
    }
    if (step_deg_out != NULL) {
        *step_deg_out = deg;
    }
}

void koleos_ble_get_remote_info(koleos_ble_remote_info_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        out->state = s_hid_state;
        out->has_bond = s_has_bond;
        out->connected = (s_hid_conn_handle != BLE_HS_CONN_HANDLE_NONE &&
                          s_hid_state == KOLEOS_BLE_REM_READY);
        snprintf(out->peer_name, sizeof(out->peer_name), "%s", s_bond_name);
        out->last_rssi = s_last_rssi;
        xSemaphoreGive(s_mux);
    }
}

#else

bool koleos_ble_init(void)
{
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
    }
    koleos_tl_init(&s_tl);
    koleos_remote_init(&s_rem);
    s_act_head = 0u;
    s_act_tail = 0u;
    s_act_cnt = 0u;
    atomic_store(&s_connected, false);
    atomic_store(&s_disconnect_pending, false);
    ESP_LOGW(TAG, "BLE disabled in sdkconfig (ESP32-S2 has no BT hardware)");
    return false;
}

void koleos_ble_stop(void)
{
}

void koleos_ble_start_pair(uint32_t duration_ms)
{
    (void)duration_ms;
}

void koleos_ble_clear_bond(void)
{
}

void koleos_ble_dial_haptic(koleos_haptic_kind_t kind)
{
    (void)kind;
}

void koleos_ble_set_dial_cfg(uint16_t cpr, uint16_t step_deg)
{
    (void)cpr;
    (void)step_deg;
}

void koleos_ble_get_dial_cfg(uint16_t *cpr_out, uint16_t *step_deg_out)
{
    if (cpr_out != NULL) {
        *cpr_out = 0u;
    }
    if (step_deg_out != NULL) {
        *step_deg_out = 15u;
    }
}

void koleos_ble_get_remote_info(koleos_ble_remote_info_t *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
}

#endif

void koleos_ble_tick(uint32_t now_ms, bool suppress_preempt, koleos_tl_view_t *out)
{
    bool cancel_scan = false;
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    bool do_clear = false;
    bool del_addr_valid = false;
    ble_addr_t del_addr;
    uint16_t clear_term_handle = BLE_HS_CONN_HANDLE_NONE;
    bool cancel_conn = false;

    bool do_pair = false;
    bool do_save_dial = false;
    uint16_t save_cpr = 0u;
    uint16_t save_deg = 15u;
    uint32_t pair_dur = KOLEOS_BLE_PAIR_DEF_MS;
    uint16_t pair_term_handle = BLE_HS_CONN_HANDLE_NONE;
    uint16_t hap_conn = BLE_HS_CONN_HANDLE_NONE;
    uint16_t hap_handle = 0u;
    uint8_t hap_props = 0u;
    uint8_t hap_buf[16];
    size_t hap_len = 0u;
    memset(&del_addr, 0, sizeof(del_addr));
#endif
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (atomic_exchange(&s_disconnect_pending, false)) {
            koleos_tl_on_disconnect(&s_tl);
        }
        koleos_tl_tick(&s_tl, now_ms, suppress_preempt, atomic_load(&s_connected), out);

        koleos_remote_action_t ract;
        if (koleos_remote_tick(&s_rem, now_ms, &ract)) {
            push_remote_action_locked(&ract);
        }
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
        if (atomic_exchange(&s_clear_bond_pending, false)) {
            do_clear = true;
            if (s_pending_del_addr_valid) {
                del_addr = s_pending_del_addr;
                del_addr_valid = true;
                s_pending_del_addr_valid = false;
            } else if (s_has_bond) {
                del_addr = s_bond_addr;
                del_addr_valid = true;
            }
            if (s_pending_cancel_conn ||
                (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE &&
                 s_hid_state == KOLEOS_BLE_REM_CONNECTING)) {
                cancel_conn = true;
            }
            s_pending_cancel_conn = false;
            s_has_bond = false;
            s_pair_window_active = false;
            memset(&s_bond_addr, 0, sizeof(s_bond_addr));
            memset(s_bond_name, 0, sizeof(s_bond_name));
            clear_term_handle = s_hid_conn_handle;
            if (clear_term_handle == BLE_HS_CONN_HANDLE_NONE) {
                s_hid_state = KOLEOS_BLE_REM_UNPAIRED;
            }
        }
        if (atomic_exchange(&s_start_pair_pending, false)) {
            do_pair = true;
            pair_dur = s_start_pair_dur_ms;
            s_pair_window_active = true;
            s_pair_deadline_ms = now_ms + pair_dur;
            pair_term_handle = s_hid_conn_handle;
            if (pair_term_handle == BLE_HS_CONN_HANDLE_NONE) {
                s_hid_state = KOLEOS_BLE_REM_PAIRING;
            }
        }
        if (s_pair_window_active && (int32_t)(now_ms - s_pair_deadline_ms) >= 0) {
            s_pair_window_active = false;
            if (s_hid_conn_handle == BLE_HS_CONN_HANDLE_NONE && s_hid_state == KOLEOS_BLE_REM_PAIRING) {
                s_hid_state = s_has_bond ? KOLEOS_BLE_REM_SEARCHING : KOLEOS_BLE_REM_UNPAIRED;
                cancel_scan = !s_has_bond;
            }
        }
        int pending_hap = atomic_exchange(&s_pending_haptic, (int)KOLEOS_HAPTIC_NONE);
        if (pending_hap != (int)KOLEOS_HAPTIC_NONE &&
            s_hid_conn_handle != BLE_HS_CONN_HANDLE_NONE &&
            s_haptic_val_handle != 0u &&
            s_hid_map.has_haptic_out) {
            hap_len = koleos_hid_build_haptic_report(&s_hid_map,
                                                     (koleos_haptic_kind_t)pending_hap,
                                                     hap_buf, sizeof(hap_buf));
            if (hap_len > 0u) {
                hap_conn = s_hid_conn_handle;
                hap_handle = s_haptic_val_handle;
                hap_props = s_haptic_props;
            }
        }
        if (atomic_exchange(&s_dial_cfg_dirty, false)) {
            do_save_dial = true;
            save_cpr = s_dial_cpr;
            save_deg = s_dial_step_deg;
        }
#endif
        xSemaphoreGive(s_mux);
    } else if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    /* Execute NVS erasures and NimBLE GAP actions outside s_mux on ui_task
     * (12 KB internal SRAM stack). */
    if (do_save_dial) {
        save_dial_cfg_nvs(save_cpr, save_deg);
    }
    if (do_clear) {
        erase_bond_nvs();
        if (atomic_load(&s_inited)) {
            if (del_addr_valid) {
                (void)ble_store_util_delete_peer(&del_addr);
            }
            if (clear_term_handle != BLE_HS_CONN_HANDLE_NONE) {
                (void)ble_gap_terminate(clear_term_handle, BLE_ERR_REM_USER_CONN_TERM);
            } else {
                if (cancel_conn) {
                    (void)ble_gap_conn_cancel();
                }
                (void)ble_gap_disc_cancel();
            }
        }
        BLE_LOGI("Cleared bonded BLE remote");
    }
    if (do_pair && atomic_load(&s_inited)) {
        if (pair_term_handle != BLE_HS_CONN_HANDLE_NONE) {
            if (!do_clear || pair_term_handle != clear_term_handle) {
                (void)ble_gap_terminate(pair_term_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
        } else {
            if (!do_clear) {
                (void)ble_gap_conn_cancel();
                (void)ble_gap_disc_cancel();
            }
            start_hid_scan();
        }
        BLE_LOGI("Pairing scan enabled (%u ms, min_rssi=%d)",
                 (unsigned)pair_dur, (int)KOLEOS_BLE_PAIR_MIN_RSSI);
    } else if (cancel_scan && !do_clear) {
        (void)ble_gap_disc_cancel();
    }
    if (hap_len > 0u && !do_clear && hap_conn != BLE_HS_CONN_HANDLE_NONE && atomic_load(&s_inited)) {
        if ((hap_props & BLE_GATT_CHR_PROP_WRITE_NO_RSP) != 0u) {
            (void)ble_gattc_write_no_rsp_flat(hap_conn, hap_handle, hap_buf, (uint16_t)hap_len);
        } else {
            (void)ble_gattc_write_flat(hap_conn, hap_handle, hap_buf, (uint16_t)hap_len, NULL, NULL);
        }
    }
#else
    (void)cancel_scan;
#endif
}

bool koleos_ble_pop_remote_action(koleos_remote_action_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    bool ok = false;
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (s_act_cnt > 0u) {
            *out = s_act_q[s_act_head];
            s_act_head = (uint8_t)((s_act_head + 1u) % REMOTE_Q_CAP);
            s_act_cnt--;
            ok = true;
        }
        xSemaphoreGive(s_mux);
    }
    return ok;
}

void koleos_ble_dismiss_alert(void)
{
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
        koleos_tl_clear(&s_tl);
        xSemaphoreGive(s_mux);
    }
}

bool koleos_ble_is_connected(void)
{
    return atomic_load(&s_connected);
}
