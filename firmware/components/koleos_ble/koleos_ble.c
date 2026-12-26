#include "koleos_ble.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

#include <stdatomic.h>

static const char *TAG = "koleos_ble";

static SemaphoreHandle_t s_mux;
static koleos_tl_state_t s_tl;
static _Atomic bool s_connected;
static _Atomic bool s_disconnect_pending;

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

#include <stdio.h>
#include <string.h>

#define KOLEOS_BLE_DEVICE_NAME "Koleos-HUD"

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

static uint8_t s_own_addr_type;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_tx_val_handle;
static _Atomic bool s_inited;

static void start_advertising(void);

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
        ESP_LOGW(TAG, "Ignored invalid traffic packet (%u bytes)", (unsigned)rx_len);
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

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            atomic_store(&s_disconnect_pending, false);
            atomic_store(&s_connected, true);
            ESP_LOGI(TAG, "Phone BLE connected (handle=%u)", (unsigned)s_conn_handle);
        } else {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        atomic_store(&s_connected, false);
        if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
            atomic_store(&s_disconnect_pending, false);
            koleos_tl_on_disconnect(&s_tl);
            xSemaphoreGive(s_mux);
        } else {
            atomic_store(&s_disconnect_pending, true);
            ESP_LOGW(TAG, "BLE disconnect cleanup deferred");
        }
        ESP_LOGI(TAG, "Phone BLE disconnected; resuming advertising");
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
                           &adv_params, gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "ble_gap_adv_start failed: %d", rc);
    }
}

static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_util_ensure_addr failed: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto failed: %d", rc);
        return;
    }
    start_advertising();
    ESP_LOGI(TAG, "BLE advertising as %s", KOLEOS_BLE_DEVICE_NAME);
}

static void ble_on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE host reset: reason=%d", reason);
}

static void nimble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

bool koleos_ble_init(void)
{
    if (s_inited) {
        return true;
    }
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
        if (s_mux == NULL) {
            return false;
        }
    }
    koleos_tl_init(&s_tl);
    atomic_store(&s_connected, false);
    atomic_store(&s_disconnect_pending, false);

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;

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
    (void)ble_gap_adv_stop();
    int rc = nimble_port_stop();
    if (rc != 0) {
        ESP_LOGW(TAG, "nimble_port_stop failed: %d", rc);
    }
}

#else

bool koleos_ble_init(void)
{
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
    }
    koleos_tl_init(&s_tl);
    atomic_store(&s_connected, false);
    atomic_store(&s_disconnect_pending, false);
    ESP_LOGW(TAG, "BLE disabled in sdkconfig (ESP32-S2 has no BT hardware)");
    return false;
}

void koleos_ble_stop(void)
{
}

#endif

void koleos_ble_tick(uint32_t now_ms, bool suppress_preempt, koleos_tl_view_t *out)
{
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (atomic_exchange(&s_disconnect_pending, false)) {
            koleos_tl_on_disconnect(&s_tl);
        }
        koleos_tl_tick(&s_tl, now_ms, suppress_preempt, atomic_load(&s_connected), out);
        xSemaphoreGive(s_mux);
    } else if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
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
