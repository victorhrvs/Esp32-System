#include "ble_service.h"
#include "system_config_loader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "ble_service";

#define OBD_MIN_RECONNECT_MS    2000U
#define OBD_MAX_RECONNECT_MS    60000U
#define OBD_GATT_DISC_TMO_MS    10000U
#define PHONE_WAKE_ADV_DUR_MS   30000U

typedef struct {
    bool in_use;
    bool connected;
    bool connecting;
    uint8_t mac[6];
    uint8_t addr_type;
    ble_hid_type_t hid_type;
    char name[BLE_SERVICE_MAX_NAME_LEN];
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    void *hid_dev;
#endif
} hid_slot_t;

static int s_refcount = 0;
static bool s_active = false;
static bool s_scanning = false;
static bool s_connected = false;
static bool s_auto_reconnect_active = false;
static volatile bool s_pending_deinit = false;
static volatile bool s_deiniting = false;
static uint32_t s_last_reconnect_ms = 0U;
static ble_service_callbacks_t s_cbs = {0};
static ble_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

static ble_service_device_t s_devices[BLE_SERVICE_MAX_DEVICES];
static int s_device_count = 0;
static hid_slot_t s_hid_slots[BLE_HID_MAX_CONNECTIONS];

/* Estado servidor GATT 0xFF50 (Android AutoMonitor) */
static ble_phone_callbacks_t s_phone_cbs = {0};
static bool s_phone_server_enabled = false;
static bool s_phone_connected = false;
static bool s_phone_obd_subscribed = false;
static bool s_phone_car_event_subscribed = false;
static bool s_phone_wifi_subscribed = false;
static char s_phone_wifi_payload[64] = "IDLE";
static bool s_wake_active = false;
static uint8_t s_wake_seq = 0U;
static uint32_t s_wake_expires_ms = 0U;

/* Estado sessao cliente OBD2 */
static ble_obd_config_t s_obd_cfg = {0};
static bool s_obd_active = false;
static bool s_obd_connecting = false;
static bool s_obd_manual_connecting = false;
static bool s_obd_ready = false;
static bool s_obd_paused_for_wifi = false;
static uint8_t s_obd_reconnect_attempt = 0U;
static bool s_obd_reconnect_pending = false;
static uint32_t s_obd_reconnect_due_ms = 0U;
static uint32_t s_obd_disc_start_ms = 0U;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static uint32_t s_obd_connected_at_ms = 0U;
static uint32_t s_obd_last_write_err_ms = 0U;
#endif
static uint32_t s_last_tick_ms = 0U;
static uint8_t s_last_connected_mac[6] = {0};
static bool s_has_last_connected_mac = false;

/* Estado modo exclusivo BLE HID Mouse (Trackpad) */
static volatile bool s_hid_mouse_active = false;
static volatile ble_hid_mouse_state_t s_hid_mouse_state = BLE_HID_MOUSE_OFF;
static ble_hid_mouse_config_t s_hid_mouse_cfg = {0};
static char s_hid_mouse_name[BLE_SERVICE_MAX_NAME_LEN] = "ESP32-S3 Trackpad";
static uint8_t s_hid_mouse_addr[6] = {0};
static bool s_saved_phone_server_enabled = false;
static bool s_saved_auto_reconnect_active = false;
static ble_hid_mouse_send_hook_t s_hid_mouse_send_hook = NULL;

/* --- Helpers puros testaveis --- */

void ble_service_format_static_random_addr(uint8_t addr[6])
{
    if (addr == NULL) {
        return;
    }
    /* BLE Core Spec: Random Static Address exige bits 47:46 = 11 (MSB de addr[5] = 0xC0) */
    addr[5] = (uint8_t)((addr[5] & 0x3FU) | 0xC0U);

    uint8_t or_low = 0U;
    uint8_t and_low = 0xFFU;
    for (int i = 0; i < 5; i++) {
        or_low |= addr[i];
        and_low &= addr[i];
    }
    uint8_t top_low = (uint8_t)(addr[5] & 0x3FU);
    /* Nao pode ter todos os 46 bits iguais a 0 nem todos iguais a 1 */
    if ((or_low | top_low) == 0U) {
        addr[0] = 0x01U;
    } else if (and_low == 0xFFU && top_low == 0x3FU) {
        addr[0] = 0xFEU;
    }
}

bool ble_service_is_obd_device_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    return (strstr(name, "OBDII") != NULL || strstr(name, "ODBII") != NULL);
}

uint32_t ble_service_calc_reconnect_delay_ms(uint8_t attempt)
{
    if (attempt == 0U) {
        return OBD_MIN_RECONNECT_MS;
    }
    if (attempt >= 5U) {
        return OBD_MAX_RECONNECT_MS;
    }
    uint32_t delay_ms = OBD_MIN_RECONNECT_MS << attempt;
    if (delay_ms > OBD_MAX_RECONNECT_MS) {
        delay_ms = OBD_MAX_RECONNECT_MS;
    }
    return delay_ms;
}

size_t ble_service_format_wake_payload(bool active, uint8_t seq, char *out_buf, size_t out_size)
{
    if (out_buf == NULL || out_size == 0) {
        return 0;
    }
    int n;
    if (active && seq > 0U) {
        n = snprintf(out_buf, out_size, "CAR_ON:%u", (unsigned)seq);
    } else {
        n = snprintf(out_buf, out_size, "IDLE:0");
    }
    if (n < 0) {
        out_buf[0] = '\0';
        return 0;
    }
    if ((size_t)n >= out_size) {
        return out_size - 1;
    }
    return (size_t)n;
}

void ble_service_build_wake_svc_data(bool active, uint8_t seq, uint8_t out_data[4])
{
    if (out_data == NULL) {
        return;
    }
    out_data[0] = 0x50U;
    out_data[1] = 0xFFU;
    out_data[2] = active ? 0x01U : 0x00U;
    out_data[3] = (active && seq > 0U) ? seq : 0x00U;
}

bool ble_service_parse_time_payload(const uint8_t *data, size_t len, uint32_t *out_epoch)
{
    if (data == NULL || len == 0 || out_epoch == NULL) {
        return false;
    }
    uint32_t epoch = 0U;
    if (len == 4U) {
        epoch = ((uint32_t)data[0]) |
                ((uint32_t)data[1] << 8) |
                ((uint32_t)data[2] << 16) |
                ((uint32_t)data[3] << 24);
    } else if (len < 32U) {
        char buf[32];
        memcpy(buf, data, len);
        buf[len] = '\0';
        char *endp = NULL;
        unsigned long parsed = strtoul(buf, &endp, 10);
        if (endp == buf) {
            return false;
        }
        while (*endp == ' ' || *endp == '\r' || *endp == '\n' || *endp == '\t') {
            endp++;
        }
        if (*endp != '\0') {
            return false;
        }
        epoch = (uint32_t)parsed;
    } else {
        return false;
    }

    if (epoch < 1700000000U) {
        return false;
    }
    *out_epoch = epoch;
    return true;
}

static bool mac_is_nonzero(const uint8_t mac[6])
{
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0) {
            return true;
        }
    }
    return false;
}

static void notify_status(const char *msg)
{
    if (s_cbs.on_status_update != NULL && msg != NULL) {
        s_cbs.on_status_update(msg);
    }
}

static void notify_list(void)
{
    if (s_cbs.on_scan_list_update != NULL) {
        s_cbs.on_scan_list_update();
    }
}

static void notify_hid_state(void)
{
    if (s_cbs.on_hid_state_changed != NULL) {
        s_cbs.on_hid_state_changed();
    }
}

static int count_hid_slots_locked(bool connected_only)
{
    int count = 0;
    for (int i = 0; i < BLE_HID_MAX_CONNECTIONS; i++) {
        if (s_hid_slots[i].in_use && (!connected_only || s_hid_slots[i].connected)) {
            count++;
        }
    }
    return count;
}

static int find_hid_slot_by_mac_locked(const uint8_t mac[6])
{
    for (int i = 0; i < BLE_HID_MAX_CONNECTIONS; i++) {
        if (s_hid_slots[i].in_use && memcmp(s_hid_slots[i].mac, mac, 6) == 0) {
            return i;
        }
    }
    return -1;
}

static int alloc_hid_slot_locked(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t type, const char *name)
{
    int idx = find_hid_slot_by_mac_locked(mac);
    if (idx >= 0) {
        return idx;
    }
    for (int i = 0; i < BLE_HID_MAX_CONNECTIONS; i++) {
        if (!s_hid_slots[i].in_use) {
            memset(&s_hid_slots[i], 0, sizeof(hid_slot_t));
            s_hid_slots[i].in_use = true;
            memcpy(s_hid_slots[i].mac, mac, 6);
            s_hid_slots[i].addr_type = addr_type;
            s_hid_slots[i].hid_type = type;
            if (name != NULL && name[0] != '\0') {
                snprintf(s_hid_slots[i].name, BLE_SERVICE_MAX_NAME_LEN, "%s", name);
            }
            return i;
        }
    }
    return -1;
}

static void save_paired_hid_entry(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t type, const char *name)
{
    system_paired_hid_t item;
    memset(&item, 0, sizeof(item));
    memcpy(item.mac, mac, 6);
    item.addr_type = addr_type;
    item.hid_type = (uint8_t)type;
    if (name != NULL && name[0] != '\0') {
        snprintf(item.name, SYSTEM_CONFIG_HID_NAME_LEN, "%s", name);
    } else {
        snprintf(item.name, SYSTEM_CONFIG_HID_NAME_LEN, "HID %02X:%02X", mac[4], mac[5]);
    }
    (void)system_config_upsert_paired_hid(&item);
}

static bool has_any_stack_hold_locked(void)
{
    if (s_refcount > 0) {
        return true;
    }
    if (count_hid_slots_locked(false) > 0) {
        return true;
    }
    if (s_auto_reconnect_active) {
        return true;
    }
    if (s_phone_server_enabled) {
        return true;
    }
    if (s_obd_active) {
        return true;
    }
    return false;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_hidh.h"
#include "esp_hidd.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_gatt.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

extern void ble_store_config_init(void);

static SemaphoreHandle_t s_ble_mutex = NULL;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_phone_obd_val_handle = 0;
static uint16_t s_phone_car_event_val_handle = 0;
static uint16_t s_phone_wifi_val_handle = 0;

static uint16_t s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_obd_write_handle = 0;
static uint16_t s_obd_notify_handle = 0;
static uint16_t s_obd_cccd_handle = 0;
static uint16_t s_obd_svc_end_handle = 0;
static bool s_obd_notif_subscribed = false;

static esp_hidd_dev_t *s_hidd_dev = NULL;
static uint16_t s_hidd_conn_handle = BLE_HS_CONN_HANDLE_NONE;

static volatile bool s_host_synced = false;
static volatile bool s_pending_scan = false;
static bool s_hidh_inited = false;
static struct ble_gap_event_listener s_gap_listener;
static bool s_gap_listener_reg = false;

typedef struct {
    uint8_t mac[6];
    uint8_t addr_type;
    ble_hid_type_t hint;
} hid_connect_req_t;

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg);
static void real_start_advertise(void);
static void real_refresh_advertise(void);

static void ensure_mutex(void)
{
    if (s_ble_mutex == NULL) {
        s_ble_mutex = xSemaphoreCreateMutex();
    }
}

static void lock_ble(void)
{
    ensure_mutex();
    if (s_ble_mutex != NULL) {
        xSemaphoreTake(s_ble_mutex, portMAX_DELAY);
    }
}

static void unlock_ble(void)
{
    if (s_ble_mutex != NULL) {
        xSemaphoreGive(s_ble_mutex);
    }
}

static bool matches_obd_mac_le(const uint8_t disc_val[6], const uint8_t cfg_mac[6])
{
    if (!mac_is_nonzero(cfg_mac)) {
        return false;
    }
    return (disc_val[5] == cfg_mac[0] &&
            disc_val[4] == cfg_mac[1] &&
            disc_val[3] == cfg_mac[2] &&
            disc_val[2] == cfg_mac[3] &&
            disc_val[1] == cfg_mac[4] &&
            disc_val[0] == cfg_mac[5]);
}

/* --- GATT Server 0xFF50 para AutoMonitor --- */

static int phone_gatt_time_write(uint16_t conn_handle, uint16_t attr_handle,
                                 struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len >= 32) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    uint8_t buf[32];
    if (os_mbuf_copydata(ctxt->om, 0, len, buf) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    uint32_t epoch = 0;
    if (!ble_service_parse_time_payload(buf, len, &epoch)) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (s_phone_cbs.on_phone_time_sync != NULL) {
        s_phone_cbs.on_phone_time_sync(epoch);
    }
    return 0;
}

static int phone_gatt_gps_write(uint16_t conn_handle, uint16_t attr_handle,
                                struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len >= 96) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    char buf[96];
    if (os_mbuf_copydata(ctxt->om, 0, len, buf) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    buf[len] = '\0';
    if (s_phone_cbs.on_phone_gps_rx != NULL) {
        s_phone_cbs.on_phone_gps_rx(buf);
    }
    return 0;
}

static int phone_gatt_obd_read(uint16_t conn_handle, uint16_t attr_handle,
                               struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    char payload[96];
    int len = 0;
    if (s_phone_cbs.on_phone_obd_read != NULL) {
        len = s_phone_cbs.on_phone_obd_read(payload, sizeof(payload));
    }
    if (len <= 0) {
        len = snprintf(payload, sizeof(payload), "0.00,0.0,0.0,0.0,0.0,0.0");
    }
    int rc = os_mbuf_append(ctxt->om, payload, (uint16_t)len);
    return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int phone_gatt_car_event_read(uint16_t conn_handle, uint16_t attr_handle,
                                     struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    char payload[24];
    size_t len = ble_service_format_wake_payload(s_wake_active, s_wake_seq, payload, sizeof(payload));
    int rc = os_mbuf_append(ctxt->om, payload, (uint16_t)len);
    return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int phone_gatt_wifi_session_read(uint16_t conn_handle, uint16_t attr_handle,
                                        struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    char payload[64];
    lock_ble();
    snprintf(payload, sizeof(payload), "%s", s_phone_wifi_payload[0] != '\0' ? s_phone_wifi_payload : "IDLE");
    unlock_ble();
    int rc = os_mbuf_append(ctxt->om, payload, (uint16_t)strlen(payload));
    return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_svc_def s_phone_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0xFF50),
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = BLE_UUID16_DECLARE(0xFF51),
                .access_cb = phone_gatt_time_write,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = BLE_UUID16_DECLARE(0xFF52),
                .access_cb = phone_gatt_gps_write,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = BLE_UUID16_DECLARE(0xFF53),
                .access_cb = phone_gatt_obd_read,
                .val_handle = &s_phone_obd_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            {
                .uuid = BLE_UUID16_DECLARE(0xFF54),
                .access_cb = phone_gatt_car_event_read,
                .val_handle = &s_phone_car_event_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            {
                .uuid = BLE_UUID16_DECLARE(0xFF55),
                .access_cb = phone_gatt_wifi_session_read,
                .val_handle = &s_phone_wifi_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

static bool send_phone_wake_notify(void)
{
    if (s_phone_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_phone_car_event_val_handle == 0) {
        return false;
    }
    char payload[24];
    size_t len = ble_service_format_wake_payload(true, s_wake_seq, payload, sizeof(payload));
    struct os_mbuf *om = ble_hs_mbuf_from_flat(payload, (uint16_t)len);
    if (om == NULL) {
        return false;
    }
    return (ble_gatts_notify_custom(s_phone_conn_handle, s_phone_car_event_val_handle, om) == 0);
}

static void real_start_advertise(void)
{
    if (!s_host_synced || !s_phone_server_enabled || s_phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    if (ble_gap_adv_active()) {
        return;
    }

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)SYS_BLE_DEVICE_NAME;
    fields.name_len = (uint8_t)strlen(SYS_BLE_DEVICE_NAME);
    fields.name_is_complete = 1;

    static ble_uuid16_t s_adv_uuids[] = { BLE_UUID16_INIT(0xFF50) };
    fields.uuids16 = s_adv_uuids;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    uint8_t svc_data[4];
    ble_service_build_wake_svc_data(s_wake_active, s_wake_seq, svc_data);
    fields.svc_data_uuid16 = svc_data;
    fields.svc_data_uuid16_len = sizeof(svc_data);

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields failed: rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params adv_params;
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = BLE_GAP_ADV_FAST_INTERVAL1_MIN;
    adv_params.itvl_max = BLE_GAP_ADV_FAST_INTERVAL1_MAX;

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                           &adv_params, ble_gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "ble_gap_adv_start failed: rc=%d", rc);
    } else {
        ESP_LOGI(TAG, "BLE advertising active (%s, 0xFF50)", SYS_BLE_DEVICE_NAME);
    }
}

static void real_refresh_advertise(void)
{
    if (!s_host_synced || s_phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }
    if (s_phone_server_enabled) {
        real_start_advertise();
    }
}

/* --- Descoberta GATT Cliente ELM327 --- */

static int obd_on_cccd_write(uint16_t conn_handle, const struct ble_gatt_error *error,
                             struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    if (conn_handle == s_obd_conn_handle && error != NULL && error->status == 0) {
        lock_ble();
        s_obd_notif_subscribed = true;
        s_obd_ready = true;
        s_obd_disc_start_ms = 0U;
        unlock_ble();
        ESP_LOGI(TAG, "OBD2 GATT notifications enabled (wr=%u nt=%u cccd=%u)",
                 (unsigned)s_obd_write_handle, (unsigned)s_obd_notify_handle, (unsigned)s_obd_cccd_handle);
        if (s_obd_cfg.on_obd_ready != NULL) {
            s_obd_cfg.on_obd_ready();
        }
    } else if (error != NULL && error->status != 0) {
        ESP_LOGW(TAG, "OBD2 CCCD write failed: status=%d", error->status);
    }
    return 0;
}

static int obd_on_dsc_disc(uint16_t conn_handle, const struct ble_gatt_error *error,
                           uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle; (void)arg;
    if (error != NULL && error->status != 0 && error->status != BLE_HS_EDONE) {
        ESP_LOGW(TAG, "OBD2 dsc disc failed: status=%d", error->status);
    }
    if (error != NULL && error->status == 0 && dsc != NULL) {
        if (ble_uuid_u16(&dsc->uuid.u) == 0x2902) {
            s_obd_cccd_handle = dsc->handle;
        }
    }
    if (dsc == NULL && s_obd_cccd_handle != 0 && !s_obd_notif_subscribed) {
        uint8_t val[2] = {0x01, 0x00};
        int rc = ble_gattc_write_flat(conn_handle, s_obd_cccd_handle, val, 2, obd_on_cccd_write, NULL);
        if (rc != 0) {
            ESP_LOGW(TAG, "OBD2 CCCD write submit failed: rc=%d", rc);
        }
    }
    return 0;
}

static int obd_on_chr_disc(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (error != NULL && error->status != 0 && error->status != BLE_HS_EDONE) {
        ESP_LOGW(TAG, "OBD2 chr disc failed: status=%d", error->status);
    }
    if (error != NULL && error->status == 0 && chr != NULL) {
        uint16_t u16 = ble_uuid_u16(&chr->uuid.u);
        if ((chr->properties & BLE_GATT_CHR_PROP_WRITE) ||
            (chr->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP)) {
            if (s_obd_write_handle == 0 || u16 == 0xFFF2 || u16 == 0xFFE1) {
                s_obd_write_handle = chr->val_handle;
            }
        }
        if ((chr->properties & BLE_GATT_CHR_PROP_NOTIFY) ||
            (chr->properties & BLE_GATT_CHR_PROP_INDICATE)) {
            if (s_obd_notify_handle == 0 || u16 == 0xFFF1 || u16 == 0xFFE1) {
                s_obd_notify_handle = chr->val_handle;
                int rc = ble_gattc_disc_all_dscs(conn_handle, chr->val_handle, s_obd_svc_end_handle,
                                                 obd_on_dsc_disc, NULL);
                if (rc != 0) {
                    ESP_LOGW(TAG, "OBD2 disc_all_dscs failed: rc=%d", rc);
                }
            }
        }
    }
    return 0;
}

static int obd_on_svc_disc(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_svc *service, void *arg)
{
    (void)arg;
    if (error != NULL && error->status != 0 && error->status != BLE_HS_EDONE) {
        ESP_LOGW(TAG, "OBD2 svc disc failed: status=%d", error->status);
    }
    if (error != NULL && error->status == 0 && service != NULL) {
        uint16_t uuid16 = ble_uuid_u16(&service->uuid.u);
        if (uuid16 == 0x1800 || uuid16 == 0x1801) {
            return 0;
        }
        s_obd_svc_end_handle = service->end_handle;
        int rc = ble_gattc_disc_all_chrs(conn_handle, service->start_handle, service->end_handle,
                                         obd_on_chr_disc, NULL);
        if (rc != 0) {
            ESP_LOGW(TAG, "OBD2 disc_all_chrs failed: rc=%d", rc);
        }
    }
    return 0;
}

static void schedule_obd_reconnect_locked(uint32_t now_ms)
{
    if (!s_obd_active || s_obd_paused_for_wifi || !mac_is_nonzero(s_obd_cfg.target_mac)) {
        return;
    }
    if (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    uint32_t delay = ble_service_calc_reconnect_delay_ms(s_obd_reconnect_attempt);
    if (s_obd_reconnect_attempt < 10U) {
        s_obd_reconnect_attempt++;
    }
    s_obd_reconnect_pending = true;
    s_obd_reconnect_due_ms = now_ms + delay;
    ESP_LOGI(TAG, "OBD2 reconnect scheduled in %lu ms (attempt %u)",
             (unsigned long)delay, (unsigned)s_obd_reconnect_attempt);
}

/* --- HID Host --- */

static ble_hid_type_t map_esp_hid_usage(esp_hid_usage_t usage)
{
    if (usage == ESP_HID_USAGE_KEYBOARD) {
        return BLE_HID_TYPE_KEYBOARD;
    }
    if (usage == ESP_HID_USAGE_MOUSE) {
        return BLE_HID_TYPE_MOUSE;
    }
    if (usage == ESP_HID_USAGE_GAMEPAD || usage == ESP_HID_USAGE_JOYSTICK) {
        return BLE_HID_TYPE_GAMEPAD;
    }
    return BLE_HID_TYPE_NONE;
}

static ble_hid_type_t appearance_to_hid_type(uint16_t appearance)
{
    switch (appearance) {
        case ESP_HID_APPEARANCE_KEYBOARD: return BLE_HID_TYPE_KEYBOARD;
        case ESP_HID_APPEARANCE_MOUSE: return BLE_HID_TYPE_MOUSE;
        case ESP_HID_APPEARANCE_GAMEPAD:
        case ESP_HID_APPEARANCE_JOYSTICK: return BLE_HID_TYPE_GAMEPAD;
        case ESP_HID_APPEARANCE_GENERIC: return BLE_HID_TYPE_COMBO;
        default: return BLE_HID_TYPE_NONE;
    }
}

static void hidh_event_cb(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_hidh_event_data_t *param = (esp_hidh_event_data_t *)event_data;
    if (param == NULL) {
        return;
    }

    switch ((esp_hidh_event_t)id) {
        case ESP_HIDH_OPEN_EVENT: {
            esp_hidh_dev_t *dev = param->open.dev;
            if (dev == NULL) {
                break;
            }
            const uint8_t *bda = esp_hidh_dev_bda_get(dev);
            if (bda == NULL) {
                break;
            }
            const char *dname = esp_hidh_dev_name_get(dev);
            ble_hid_type_t htype = map_esp_hid_usage(esp_hidh_dev_usage_get(dev));
            uint8_t addr_type = 0;

            lock_ble();
            int idx = find_hid_slot_by_mac_locked(bda);
            if (idx >= 0) {
                s_hid_slots[idx].connected = true;
                s_hid_slots[idx].connecting = false;
                s_hid_slots[idx].hid_dev = dev;
                if (htype != BLE_HID_TYPE_NONE) {
                    s_hid_slots[idx].hid_type = htype;
                } else if (s_hid_slots[idx].hid_type == BLE_HID_TYPE_NONE) {
                    s_hid_slots[idx].hid_type = BLE_HID_TYPE_COMBO;
                }
                if (dname != NULL && dname[0] != '\0') {
                    snprintf(s_hid_slots[idx].name, BLE_SERVICE_MAX_NAME_LEN, "%s", dname);
                }
                addr_type = s_hid_slots[idx].addr_type;
                htype = s_hid_slots[idx].hid_type;
                dname = s_hid_slots[idx].name;
            } else if (htype == BLE_HID_TYPE_NONE) {
                htype = BLE_HID_TYPE_COMBO;
            }
            s_connected = true;
            unlock_ble();

            save_paired_hid_entry(bda, addr_type, htype, dname);
            notify_status("HID conectado");
            notify_hid_state();
            if (s_cbs.on_connected != NULL) {
                s_cbs.on_connected(bda);
            }
            break;
        }

        case ESP_HIDH_INPUT_EVENT: {
            esp_hidh_dev_t *dev = param->input.dev;
            const uint8_t *bda = (dev != NULL) ? esp_hidh_dev_bda_get(dev) : NULL;
            ble_hid_type_t htype = map_esp_hid_usage(param->input.usage);
            if (htype == BLE_HID_TYPE_NONE && bda != NULL) {
                lock_ble();
                int idx = find_hid_slot_by_mac_locked(bda);
                if (idx >= 0) {
                    htype = s_hid_slots[idx].hid_type;
                }
                unlock_ble();
            }
            if (s_cbs.on_hid_report != NULL && param->input.data != NULL && param->input.length > 0) {
                uint8_t mac_zero[6] = {0};
                s_cbs.on_hid_report(htype,
                                    param->input.report_id,
                                    param->input.data,
                                    param->input.length,
                                    bda != NULL ? bda : mac_zero);
            }
            break;
        }

        case ESP_HIDH_CLOSE_EVENT: {
            esp_hidh_dev_t *dev = param->close.dev;
            const uint8_t *bda = (dev != NULL) ? esp_hidh_dev_bda_get(dev) : NULL;
            bool should_deinit = false;

            lock_ble();
            if (bda != NULL) {
                int idx = find_hid_slot_by_mac_locked(bda);
                if (idx >= 0) {
                    memset(&s_hid_slots[idx], 0, sizeof(hid_slot_t));
                }
            }
            s_connected = (count_hid_slots_locked(true) > 0) ||
                          (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) ||
                          (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE);
            should_deinit = s_active && !has_any_stack_hold_locked();
            unlock_ble();

            if (dev != NULL) {
                (void)esp_hidh_dev_free(dev);
            }

            if (s_cbs.on_passkey_clear != NULL) {
                s_cbs.on_passkey_clear();
            }
            notify_status("HID desconectado");
            notify_hid_state();
            if (s_cbs.on_disconnected != NULL && !s_connected) {
                s_cbs.on_disconnected();
            }
            if (should_deinit) {
                s_pending_deinit = true;
            }
            break;
        }

        default:
            break;
    }
}

static int ble_gap_listener_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (s_deiniting) {
        return 0;
    }
    if (event->type == BLE_GAP_EVENT_PASSKEY_ACTION) {
        struct ble_gap_conn_desc desc;
        uint8_t mac[6] = {0};
        bool is_phone = false;
        bool is_obd = (event->passkey.conn_handle == s_obd_conn_handle &&
                       s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE);
        if (ble_gap_conn_find(event->passkey.conn_handle, &desc) == 0) {
            memcpy(mac, desc.peer_id_addr.val, 6);
            if (desc.role == BLE_GAP_ROLE_SLAVE) {
                is_phone = true;
            }
        }

        struct ble_sm_io pkey = {0};
        if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            pkey.action = BLE_SM_IOACT_NUMCMP;
            pkey.numcmp_accept = 1;
            (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
            return 0;
        }

        uint32_t passkey;
        if (is_phone) {
            passkey = SYS_PHONE_PASSKEY;
        } else if (is_obd) {
            passkey = s_obd_cfg.passkey;
        } else {
            passkey = (esp_random() % 900000U) + 100000U;
        }

        if (event->passkey.params.action == BLE_SM_IOACT_INPUT) {
            pkey.action = BLE_SM_IOACT_INPUT;
            pkey.passkey = passkey;
            (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        } else if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            pkey.action = BLE_SM_IOACT_DISP;
            pkey.passkey = passkey;
            (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
            ESP_LOGI(TAG, "Passkey display (%s): %06lu",
                     is_phone ? "phone" : (is_obd ? "obd" : "hid"),
                     (unsigned long)passkey);
            if (s_cbs.on_passkey_display != NULL) {
                s_cbs.on_passkey_display(passkey, mac);
            }
        }
    } else if (event->type == BLE_GAP_EVENT_REPEAT_PAIRING) {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            (void)ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    } else if (event->type == BLE_GAP_EVENT_ENC_CHANGE) {
        if (s_cbs.on_passkey_clear != NULL) {
            s_cbs.on_passkey_clear();
        }
        if (event->enc_change.conn_handle == s_obd_conn_handle &&
            s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE &&
            s_obd_write_handle == 0) {
            (void)ble_gattc_disc_all_svcs(s_obd_conn_handle, obd_on_svc_disc, NULL);
        }
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT) {
        if (s_cbs.on_passkey_clear != NULL) {
            s_cbs.on_passkey_clear();
        }
    }
    return 0;
}

static void hid_connect_task(void *param)
{
    hid_connect_req_t *req = (hid_connect_req_t *)param;
    if (req == NULL) {
        vTaskDelete(NULL);
        return;
    }

    int wait_ms = 0;
    while (!s_host_synced && wait_ms < 5000) {
        vTaskDelay(pdMS_TO_TICKS(100));
        wait_ms += 100;
    }

    esp_hidh_dev_t *dev = esp_hidh_dev_open(req->mac, ESP_HID_TRANSPORT_BLE, req->addr_type);
    if (dev == NULL) {
        lock_ble();
        int idx = find_hid_slot_by_mac_locked(req->mac);
        if (idx >= 0) {
            memset(&s_hid_slots[idx], 0, sizeof(hid_slot_t));
        }
        unlock_ble();
        notify_status("Falha ao conectar HID");
        notify_hid_state();
    } else {
        lock_ble();
        int idx = find_hid_slot_by_mac_locked(req->mac);
        if (idx >= 0) {
            s_hid_slots[idx].hid_dev = dev;
        }
        unlock_ble();
    }

    free(req);
    vTaskDelete(NULL);
}

static void ble_on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0) {
        ESP_LOGE(TAG, "Failed to ensure BLE address");
        return;
    }
    s_host_synced = true;
    ESP_LOGI(TAG, "NimBLE host synced");
    if (s_phone_server_enabled) {
        real_start_advertise();
    }
    if (s_pending_scan || (s_obd_active && !s_obd_paused_for_wifi && !s_obd_connecting)) {
        s_pending_scan = false;
        (void)ble_service_start_scan();
    }
}

static void ble_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "NimBLE host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool real_init_stack(void)
{
    s_host_synced = false;
    s_pending_scan = false;
    s_pending_deinit = false;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_obd_write_handle = 0;
    s_obd_notify_handle = 0;
    s_obd_cccd_handle = 0;
    s_obd_notif_subscribed = false;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ble_store_config_init();
    (void)ble_svc_gap_device_name_set(SYS_BLE_DEVICE_NAME);

    int rc = ble_gatts_count_cfg(s_phone_gatt_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_phone_gatt_svcs);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed registering GATT 0xFF50 service: rc=%d", rc);
    }

    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    esp_hidh_config_t hidh_cfg = {
        .callback = hidh_event_cb,
        .event_stack_size = 4096,
        .callback_arg = NULL,
    };
    err = esp_hidh_init(&hidh_cfg);
    if (err == ESP_OK) {
        s_hidh_inited = true;
        /* esp_hidh_init overrides sm_io_cap; restore bonding + SC + DISPLAY_ONLY for phone/HID/OBD */
        ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
        ble_hs_cfg.sm_bonding = 1;
        ble_hs_cfg.sm_mitm = 1;
        ble_hs_cfg.sm_sc = 1;
        ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
        ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    } else {
        ESP_LOGW(TAG, "esp_hidh_init failed: %s", esp_err_to_name(err));
    }

    if (!s_gap_listener_reg) {
        if (ble_gap_event_listener_register(&s_gap_listener, ble_gap_listener_cb, NULL) == 0) {
            s_gap_listener_reg = true;
        }
    }

    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "NimBLE stack (HID + GATT 0xFF50 + OBD2) initialized on demand");
    return true;
}

static void real_deinit_stack(void)
{
    for (int i = 0; i < BLE_HID_MAX_CONNECTIONS; i++) {
        if (s_hid_slots[i].in_use && s_hid_slots[i].hid_dev != NULL) {
            (void)esp_hidh_dev_close((esp_hidh_dev_t *)s_hid_slots[i].hid_dev);
            s_hid_slots[i].hid_dev = NULL;
        }
        memset(&s_hid_slots[i], 0, sizeof(hid_slot_t));
    }
    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }
    if (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_obd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (s_phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_phone_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (s_scanning) {
        (void)ble_gap_disc_cancel();
        s_scanning = false;
    }
    if (s_gap_listener_reg) {
        (void)ble_gap_event_listener_unregister(&s_gap_listener);
        s_gap_listener_reg = false;
    }

    int rc = nimble_port_stop();
    if (rc == 0) {
        esp_err_t err = nimble_port_deinit();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "nimble_port_deinit returned %s", esp_err_to_name(err));
        }
    }
    if (s_hidh_inited) {
        (void)esp_hidh_deinit();
        s_hidh_inited = false;
    }

    s_host_synced = false;
    s_pending_scan = false;
    s_connected = false;
    s_phone_connected = false;
    s_phone_obd_subscribed = false;
    s_phone_car_event_subscribed = false;
    s_obd_connecting = false;
    s_obd_ready = false;
    s_obd_notif_subscribed = false;
    s_obd_reconnect_pending = false;
    ESP_LOGI(TAG, "NimBLE stack released");
}

static bool real_start_scan(void)
{
    if (!s_host_synced) {
        s_pending_scan = true;
        notify_status("Inicializando Bluetooth...");
        return true;
    }
    if (s_obd_paused_for_wifi) {
        return false;
    }

    struct ble_gap_disc_params params;
    memset(&params, 0, sizeof(params));
    params.filter_duplicates = 1;
    params.passive = 0;
    params.itvl = 160;
    params.window = 48;

    int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, 10000, &params, ble_gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_disc failed: rc=%d", rc);
        notify_status("Falha ao iniciar busca");
        return false;
    }
    notify_status("Buscando dispositivos...");
    return true;
}

static void real_stop_scan(void)
{
    s_pending_scan = false;
    if (s_host_synced) {
        (void)ble_gap_disc_cancel();
    }
}

static bool real_connect_mac(const uint8_t mac[6], uint8_t addr_type)
{
    if (!s_host_synced) {
        return false;
    }
    ble_addr_t peer;
    peer.type = addr_type;
    memcpy(peer.val, mac, 6);
    int rc = ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &peer, 15000, NULL, ble_gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_connect failed: rc=%d", rc);
        notify_status("Falha ao conectar");
        return false;
    }
    notify_status("Conectando...");
    return true;
}

static void real_disconnect(void)
{
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

static bool real_connect_hid(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint)
{
    hid_connect_req_t *req = (hid_connect_req_t *)calloc(1, sizeof(hid_connect_req_t));
    if (req == NULL) {
        return false;
    }
    memcpy(req->mac, mac, 6);
    req->addr_type = addr_type;
    req->hint = hint;
    if (xTaskCreate(hid_connect_task, "hid_conn", 4096, req, 4, NULL) != pdPASS) {
        free(req);
        return false;
    }
    notify_status("Conectando HID...");
    return true;
}

static void real_disconnect_hid(const uint8_t mac[6])
{
    lock_ble();
    int idx = find_hid_slot_by_mac_locked(mac);
    esp_hidh_dev_t *dev = (idx >= 0) ? (esp_hidh_dev_t *)s_hid_slots[idx].hid_dev : NULL;
    unlock_ble();
    if (dev != NULL) {
        (void)esp_hidh_dev_close(dev);
    }
}

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (s_deiniting) {
        return 0;
    }
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: {
            if (s_obd_active && !s_obd_paused_for_wifi &&
                s_obd_conn_handle == BLE_HS_CONN_HANDLE_NONE &&
                !s_obd_connecting &&
                matches_obd_mac_le(event->disc.addr.val, s_obd_cfg.target_mac)) {
                (void)ble_gap_disc_cancel();
                s_scanning = false;
                s_obd_connecting = true;
                ble_addr_t peer = event->disc.addr;
                int rc = ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &peer, 15000, NULL, ble_gap_event_cb, NULL);
                if (rc != 0) {
                    ESP_LOGW(TAG, "OBD2 ble_gap_connect failed: rc=%d", rc);
                    s_obd_connecting = false;
                    lock_ble();
                    schedule_obd_reconnect_locked(s_last_tick_ms);
                    unlock_ble();
                } else {
                    notify_status("Conectando OBD2...");
                }
                return 0;
            }

            struct ble_hs_adv_fields fields;
            if (ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) != 0) {
                return 0;
            }

            char name[BLE_SERVICE_MAX_NAME_LEN] = {0};
            if (fields.name != NULL && fields.name_len > 0) {
                size_t len = fields.name_len < (BLE_SERVICE_MAX_NAME_LEN - 1)
                                 ? fields.name_len
                                 : (BLE_SERVICE_MAX_NAME_LEN - 1);
                memcpy(name, fields.name, len);
                name[len] = '\0';
            }

            bool is_hid = false;
            ble_hid_type_t htype = BLE_HID_TYPE_NONE;
            for (int i = 0; i < fields.num_uuids16; i++) {
                if (fields.uuids16[i].value == 0x1812) {
                    is_hid = true;
                    break;
                }
            }
            if (fields.appearance_is_present) {
                ble_hid_type_t at = appearance_to_hid_type(fields.appearance);
                if (at != BLE_HID_TYPE_NONE) {
                    is_hid = true;
                    htype = at;
                }
            }
            if (is_hid && htype == BLE_HID_TYPE_NONE) {
                htype = BLE_HID_TYPE_COMBO;
            }

            bool changed = false;
            lock_ble();
            int found = -1;
            for (int i = 0; i < s_device_count; i++) {
                if (memcmp(s_devices[i].mac, event->disc.addr.val, 6) == 0) {
                    found = i;
                    break;
                }
            }
            if (found >= 0) {
                s_devices[found].rssi = event->disc.rssi;
                if (s_devices[found].name[0] == '\0' && name[0] != '\0') {
                    snprintf(s_devices[found].name, BLE_SERVICE_MAX_NAME_LEN, "%s", name);
                    changed = true;
                }
                if (is_hid && !s_devices[found].is_hid) {
                    s_devices[found].is_hid = true;
                    s_devices[found].hid_type = htype;
                    changed = true;
                } else if (htype != BLE_HID_TYPE_NONE && s_devices[found].hid_type == BLE_HID_TYPE_COMBO) {
                    s_devices[found].hid_type = htype;
                    changed = true;
                }
            } else if (s_device_count < BLE_SERVICE_MAX_DEVICES) {
                ble_service_device_t *d = &s_devices[s_device_count++];
                memcpy(d->mac, event->disc.addr.val, 6);
                d->addr_type = event->disc.addr.type;
                d->rssi = event->disc.rssi;
                d->is_hid = is_hid;
                d->hid_type = htype;
                snprintf(d->name, BLE_SERVICE_MAX_NAME_LEN, "%s", name);
                changed = true;
            }
            unlock_ble();

            if (changed) {
                notify_list();
            }
            return 0;
        }

        case BLE_GAP_EVENT_DISC_COMPLETE:
            lock_ble();
            s_scanning = false;
            if (s_obd_active && !s_obd_paused_for_wifi &&
                s_obd_conn_handle == BLE_HS_CONN_HANDLE_NONE && !s_obd_connecting) {
                schedule_obd_reconnect_locked(s_last_tick_ms);
            }
            unlock_ble();
            notify_status("Busca concluida");
            return 0;

        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                struct ble_gap_conn_desc desc;
                uint8_t mac[6] = {0};
                bool is_slave = false;
                if (ble_gap_conn_find(event->connect.conn_handle, &desc) == 0) {
                    memcpy(mac, desc.peer_id_addr.val, 6);
                    is_slave = (desc.role == BLE_GAP_ROLE_SLAVE);
                }
                if (is_slave) {
                    lock_ble();
                    s_phone_conn_handle = event->connect.conn_handle;
                    s_phone_connected = true;
                    unlock_ble();
                    struct ble_gap_upd_params upd = {
                        .itvl_min = 16,
                        .itvl_max = 32,
                        .latency = 0,
                        .supervision_timeout = 600,
                    };
                    (void)ble_gap_update_params(s_phone_conn_handle, &upd);
                    ESP_LOGI(TAG, "Android companion connected (handle=%u)",
                             (unsigned)s_phone_conn_handle);
                    if (s_phone_cbs.on_phone_connected != NULL) {
                        s_phone_cbs.on_phone_connected(mac);
                    }
                    return 0;
                }

                /* Store big-endian last connected MAC */
                for (int i = 0; i < 6; i++) {
                    s_last_connected_mac[i] = mac[5 - i];
                }
                s_has_last_connected_mac = true;

                bool name_is_obd = false;
                lock_ble();
                for (int i = 0; i < s_device_count; i++) {
                    if (memcmp(s_devices[i].mac, mac, 6) == 0) {
                        name_is_obd = ble_service_is_obd_device_name(s_devices[i].name);
                        break;
                    }
                }
                bool is_obd = s_obd_connecting || s_obd_manual_connecting ||
                              (s_obd_active && (matches_obd_mac_le(mac, s_obd_cfg.target_mac) || name_is_obd));
                s_obd_manual_connecting = false;
                unlock_ble();
                if (is_obd) {
                    bool need_sec = false;
                    lock_ble();
                    s_obd_conn_handle = event->connect.conn_handle;
                    s_obd_connecting = false;
                    s_obd_reconnect_attempt = 0U;
                    s_obd_reconnect_pending = false;
                    s_obd_write_handle = 0;
                    s_obd_notify_handle = 0;
                    s_obd_cccd_handle = 0;
                    s_obd_notif_subscribed = false;
                    s_obd_ready = false;
                    s_obd_disc_start_ms = s_last_tick_ms ? s_last_tick_ms : 1U;
                    s_obd_connected_at_ms = s_last_tick_ms;
                    s_connected = true;
                    s_scanning = false;
                    need_sec = (s_obd_cfg.passkey != 0U) && !desc.sec_state.encrypted;
                    unlock_ble();
                    if (s_obd_cfg.on_obd_connected != NULL) {
                        s_obd_cfg.on_obd_connected(s_last_connected_mac);
                    }
                    if (need_sec) {
                        if (ble_gap_security_initiate(s_obd_conn_handle) != 0) {
                            (void)ble_gattc_disc_all_svcs(s_obd_conn_handle, obd_on_svc_disc, NULL);
                        }
                    } else {
                        (void)ble_gattc_disc_all_svcs(s_obd_conn_handle, obd_on_svc_disc, NULL);
                    }
                    return 0;
                }

                lock_ble();
                s_conn_handle = event->connect.conn_handle;
                s_connected = true;
                s_scanning = false;
                unlock_ble();
                notify_status("Conectado");
                if (s_cbs.on_connected != NULL) {
                    s_cbs.on_connected(mac);
                }
            } else {
                lock_ble();
                s_obd_manual_connecting = false;
                if (s_obd_connecting) {
                    s_obd_connecting = false;
                    schedule_obd_reconnect_locked(s_last_tick_ms);
                }
                s_connected = (count_hid_slots_locked(true) > 0) ||
                              (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE);
                s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                unlock_ble();
                notify_status("Falha na conexao");
                if (s_phone_server_enabled && s_phone_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
                    real_start_advertise();
                }
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            if (event->disconnect.conn.conn_handle == s_phone_conn_handle) {
                lock_ble();
                s_phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                s_phone_connected = false;
                s_phone_obd_subscribed = false;
                s_phone_car_event_subscribed = false;
                s_phone_wifi_subscribed = false;
                unlock_ble();
                ESP_LOGW(TAG, "Android companion disconnected (reason=0x%04x (%d), handle=%u)",
                         (unsigned)event->disconnect.reason, (int)event->disconnect.reason,
                         (unsigned)event->disconnect.conn.conn_handle);
                if (s_phone_cbs.on_phone_disconnected != NULL) {
                    s_phone_cbs.on_phone_disconnected();
                }
                if (s_phone_server_enabled) {
                    real_start_advertise();
                }
                return 0;
            }
            if (event->disconnect.conn.conn_handle == s_obd_conn_handle) {
                uint32_t dur_ms = 0U;
                bool was_ready = false;
                lock_ble();
                was_ready = s_obd_ready;
                if (s_obd_connected_at_ms != 0U && s_last_tick_ms >= s_obd_connected_at_ms) {
                    dur_ms = s_last_tick_ms - s_obd_connected_at_ms;
                }
                s_obd_connected_at_ms = 0U;
                s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                s_obd_connecting = false;
                s_obd_ready = false;
                s_obd_notif_subscribed = false;
                s_obd_disc_start_ms = 0U;
                s_obd_reconnect_attempt = 0U;
                s_connected = (count_hid_slots_locked(true) > 0) ||
                              (s_conn_handle != BLE_HS_CONN_HANDLE_NONE);
                schedule_obd_reconnect_locked(s_last_tick_ms);
                unlock_ble();
                ESP_LOGW(TAG, "OBD2 disconnected (reason=0x%04x (%d), handle=%u, ready=%d, duration=%lu ms)",
                         (unsigned)event->disconnect.reason, (int)event->disconnect.reason,
                         (unsigned)event->disconnect.conn.conn_handle, (int)was_ready, (unsigned long)dur_ms);
                if (s_obd_cfg.on_obd_disconnected != NULL) {
                    s_obd_cfg.on_obd_disconnected();
                }
                return 0;
            }
            lock_ble();
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_connected = (count_hid_slots_locked(true) > 0) ||
                          (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE);
            unlock_ble();
            notify_status("Desconectado");
            if (s_cbs.on_disconnected != NULL && !s_connected) {
                s_cbs.on_disconnected();
            }
            return 0;

        case BLE_GAP_EVENT_NOTIFY_RX: {
            if (event->notify_rx.conn_handle == s_obd_conn_handle &&
                s_obd_cfg.on_obd_notify != NULL) {
                uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
                if (len > 0 && len < 256) {
                    uint8_t buf[256];
                    if (os_mbuf_copydata(event->notify_rx.om, 0, len, buf) == 0) {
                        buf[len] = '\0';
                        s_obd_cfg.on_obd_notify(buf, len);
                    }
                }
            }
            return 0;
        }

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "BLE MTU updated: handle=%u mtu=%u",
                     (unsigned)event->mtu.conn_handle, (unsigned)event->mtu.value);
            return 0;

        case BLE_GAP_EVENT_SUBSCRIBE:
            if (event->subscribe.attr_handle == s_phone_obd_val_handle) {
                s_phone_obd_subscribed = (event->subscribe.cur_notify != 0);
            } else if (event->subscribe.attr_handle == s_phone_car_event_val_handle) {
                s_phone_car_event_subscribed = (event->subscribe.cur_notify != 0);
                if (s_phone_car_event_subscribed && s_wake_active && s_wake_seq > 0U) {
                    if (send_phone_wake_notify()) {
                        s_wake_active = false;
                        real_refresh_advertise();
                    }
                }
            } else if (event->subscribe.attr_handle == s_phone_wifi_val_handle) {
                s_phone_wifi_subscribed = (event->subscribe.cur_notify != 0);
                if (s_phone_wifi_subscribed && s_phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
                    char payload[64];
                    lock_ble();
                    snprintf(payload, sizeof(payload), "%s",
                             s_phone_wifi_payload[0] != '\0' ? s_phone_wifi_payload : "IDLE");
                    unlock_ble();
                    struct os_mbuf *om = ble_hs_mbuf_from_flat(payload, (uint16_t)strlen(payload));
                    if (om != NULL) {
                        (void)ble_gatts_notify_custom(s_phone_conn_handle, s_phone_wifi_val_handle, om);
                    }
                }
            }
            return 0;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            if (s_phone_server_enabled && s_phone_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
                real_start_advertise();
            }
            return 0;

        default:
            return 0;
    }
}
#else
static void lock_ble(void) {}
static void unlock_ble(void) {}

static bool real_init_stack(void) { return true; }
static void real_deinit_stack(void)
{
    s_phone_connected = false;
    s_phone_obd_subscribed = false;
    s_phone_car_event_subscribed = false;
    s_phone_wifi_subscribed = false;
    s_obd_connecting = false;
    s_obd_ready = false;
    s_obd_reconnect_pending = false;
}
static bool real_start_scan(void)
{
    notify_status("Buscando dispositivos...");
    return true;
}
static void real_stop_scan(void) {}
static bool real_connect_mac(const uint8_t mac[6], uint8_t addr_type)
{
    (void)addr_type;
    memcpy(s_last_connected_mac, mac, 6);
    s_has_last_connected_mac = true;
    s_connected = true;
    notify_status("Conectado");
    if (s_cbs.on_connected != NULL) {
        s_cbs.on_connected(mac);
    }
    return true;
}
static void real_disconnect(void)
{
    s_connected = (count_hid_slots_locked(true) > 0);
    notify_status("Desconectado");
    if (s_cbs.on_disconnected != NULL && !s_connected) {
        s_cbs.on_disconnected();
    }
}
static bool real_connect_hid(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint)
{
    int idx = find_hid_slot_by_mac_locked(mac);
    if (idx >= 0) {
        s_hid_slots[idx].connected = true;
        s_hid_slots[idx].connecting = false;
        if (hint != BLE_HID_TYPE_NONE) {
            s_hid_slots[idx].hid_type = hint;
        }
        s_connected = true;
        save_paired_hid_entry(mac, addr_type, s_hid_slots[idx].hid_type, s_hid_slots[idx].name);
    }
    notify_status("HID conectado");
    notify_hid_state();
    if (s_cbs.on_connected != NULL) {
        s_cbs.on_connected(mac);
    }
    return true;
}
static void real_disconnect_hid(const uint8_t mac[6])
{
    int idx = find_hid_slot_by_mac_locked(mac);
    if (idx >= 0) {
        memset(&s_hid_slots[idx], 0, sizeof(hid_slot_t));
    }
    s_connected = (count_hid_slots_locked(true) > 0);
    notify_status("HID desconectado");
    notify_hid_state();
    if (s_cbs.on_disconnected != NULL && !s_connected) {
        s_cbs.on_disconnected();
    }
}
static void real_start_advertise(void) {}
static void real_refresh_advertise(void) {}
static bool send_phone_wake_notify(void) { return s_phone_connected; }
#endif

static void notify_hid_mouse_state(ble_hid_mouse_state_t st)
{
    s_hid_mouse_state = st;
    if (s_hid_mouse_cfg.on_state_changed != NULL) {
        s_hid_mouse_cfg.on_state_changed(st);
    }
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

/* Report Map padrao de mouse relativo (4 bytes: buttons, dx, dy, wheel; sem Report ID) */
static const unsigned char s_mouse_report_map[] = {
    0x05, 0x01, /* USAGE_PAGE (Generic Desktop) */
    0x09, 0x02, /* USAGE (Mouse) */
    0xA1, 0x01, /* COLLECTION (Application) */
    0x09, 0x01, /*   USAGE (Pointer) */
    0xA1, 0x00, /*   COLLECTION (Physical) */
    0x05, 0x09, /*     USAGE_PAGE (Button) */
    0x19, 0x01, /*     USAGE_MINIMUM (Button 1) */
    0x29, 0x03, /*     USAGE_MAXIMUM (Button 3) */
    0x15, 0x00, /*     LOGICAL_MINIMUM (0) */
    0x25, 0x01, /*     LOGICAL_MAXIMUM (1) */
    0x95, 0x03, /*     REPORT_COUNT (3) */
    0x75, 0x01, /*     REPORT_SIZE (1) */
    0x81, 0x02, /*     INPUT (Data,Var,Abs) */
    0x95, 0x01, /*     REPORT_COUNT (1) */
    0x75, 0x05, /*     REPORT_SIZE (5) */
    0x81, 0x03, /*     INPUT (Cnst,Var,Abs) */
    0x05, 0x01, /*     USAGE_PAGE (Generic Desktop) */
    0x09, 0x30, /*     USAGE (X) */
    0x09, 0x31, /*     USAGE (Y) */
    0x09, 0x38, /*     USAGE (Wheel) */
    0x15, 0x81, /*     LOGICAL_MINIMUM (-127) */
    0x25, 0x7F, /*     LOGICAL_MAXIMUM (127) */
    0x75, 0x08, /*     REPORT_SIZE (8) */
    0x95, 0x03, /*     REPORT_COUNT (3) */
    0x81, 0x06, /*     INPUT (Data,Var,Rel) */
    0xC0,       /*   END_COLLECTION */
    0xC0        /* END_COLLECTION */
};

static esp_hid_raw_report_map_t s_mouse_report_maps[] = {
    {
        .data = s_mouse_report_map,
        .len = sizeof(s_mouse_report_map),
    },
};

static esp_hid_device_config_t s_mouse_hidd_cfg = {
    .vendor_id = 0x16C0,
    .product_id = 0x05DF,
    .version = 0x0100,
    .device_name = s_hid_mouse_name,
    .manufacturer_name = "Waveshare ESP32-S3",
    .serial_number = "TRK-0001",
    .report_maps = s_mouse_report_maps,
    .report_maps_len = 1,
};

static int hidd_gap_event_cb(struct ble_gap_event *event, void *arg);

static void hidd_start_advertise(void)
{
    if (!s_hid_mouse_active || s_deiniting || !s_host_synced) {
        return;
    }
    if (s_hidd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    if (ble_gap_adv_active()) {
        return;
    }

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.appearance = ESP_HID_APPEARANCE_MOUSE;
    fields.appearance_is_present = 1;

    static const ble_uuid16_t hid_uuid = BLE_UUID16_INIT(0x1812);
    fields.uuids16 = &hid_uuid;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    /* Orcamento ADV legado: 31 - (3 flags + 4 appearance + 4 uuid16 + 2 header nome) = 18 B */
    size_t name_len = strlen(s_hid_mouse_name);
    struct ble_hs_adv_fields rsp_fields;
    memset(&rsp_fields, 0, sizeof(rsp_fields));
    rsp_fields.tx_pwr_lvl_is_present = 1;
    rsp_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;

    if (name_len <= 18U) {
        fields.name = (uint8_t *)s_hid_mouse_name;
        fields.name_len = (uint8_t)name_len;
        fields.name_is_complete = 1;
    } else {
        fields.name = (uint8_t *)s_hid_mouse_name;
        fields.name_len = 18U;
        fields.name_is_complete = 0;
        rsp_fields.name = (uint8_t *)s_hid_mouse_name;
        rsp_fields.name_len = (uint8_t)name_len;
        rsp_fields.name_is_complete = 1;
    }

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "HIDD adv set fields failed: rc=%d", rc);
        return;
    }
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "HIDD adv rsp set fields failed: rc=%d", rc);
    }

    struct ble_gap_adv_params adv_params;
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = BLE_GAP_ADV_ITVL_MS(30);
    adv_params.itvl_max = BLE_GAP_ADV_ITVL_MS(50);

    rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, NULL, BLE_HS_FOREVER,
                           &adv_params, hidd_gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "HIDD adv start failed: rc=%d", rc);
    }
}

static void hidd_request_fast_conn_params(uint16_t conn_handle)
{
    struct ble_gap_upd_params upd = {
        .itvl_min = 6,
        .itvl_max = 12,
        .latency = 0,
        .supervision_timeout = 200,
        .min_ce_len = 0,
        .max_ce_len = 0,
    };
    (void)ble_gap_update_params(conn_handle, &upd);
}

static int hidd_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;

    if (!s_hid_mouse_active || s_deiniting) {
        return 0;
    }

    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                s_hidd_conn_handle = event->connect.conn_handle;
                hidd_request_fast_conn_params(s_hidd_conn_handle);
                (void)ble_gap_security_initiate(s_hidd_conn_handle);
                notify_hid_mouse_state(BLE_HID_MOUSE_CONNECTED);
                ESP_LOGI(TAG, "HID mouse host connected (handle=%u)", (unsigned)s_hidd_conn_handle);
            } else {
                s_hidd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                hidd_start_advertise();
            }
            return 0;

        case BLE_GAP_EVENT_CONN_UPDATE:
            if (ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
                ESP_LOGI(TAG, "HID mouse conn params: status=%d itvl=%.2fms latency=%u timeout=%ums",
                         event->conn_update.status,
                         desc.conn_itvl * 1.25f,
                         (unsigned)desc.conn_latency,
                         (unsigned)(desc.supervision_timeout * 10U));
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            s_hidd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            ESP_LOGI(TAG, "HID mouse host disconnected (reason=%d)", event->disconnect.reason);
            if (!s_deiniting && s_hid_mouse_active) {
                notify_hid_mouse_state(BLE_HID_MOUSE_ADVERTISING);
                hidd_start_advertise();
            }
            return 0;

        case BLE_GAP_EVENT_ENC_CHANGE:
            if (event->enc_change.status == 0) {
                hidd_request_fast_conn_params(event->enc_change.conn_handle);
                if (ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0 &&
                    s_hid_mouse_cfg.on_host_bonded != NULL) {
                    s_hid_mouse_cfg.on_host_bonded(desc.peer_id_addr.val, desc.peer_id_addr.type);
                }
            }
            return 0;

        case BLE_GAP_EVENT_REPEAT_PAIRING:
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
                (void)ble_store_util_delete_peer(&desc.peer_id_addr);
            }
            return BLE_GAP_REPEAT_PAIRING_RETRY;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            if (!s_deiniting && s_hid_mouse_active &&
                s_hidd_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
                hidd_start_advertise();
            }
            return 0;

        default:
            return 0;
    }
}

static void hidd_event_cb(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)handler_args; (void)base; (void)event_data;
    if (id == ESP_HIDD_CONNECT_EVENT) {
        ESP_LOGI(TAG, "esp_hidd connected");
    } else if (id == ESP_HIDD_DISCONNECT_EVENT) {
        ESP_LOGI(TAG, "esp_hidd disconnected");
    }
}

static void hidd_on_sync(void)
{
    int rc = ble_hs_id_set_rnd(s_hid_mouse_addr);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_set_rnd failed: rc=%d", rc);
    }
    s_host_synced = true;
    ESP_LOGI(TAG, "NimBLE HIDD host synced (addr=%02X:%02X:%02X:%02X:%02X:%02X)",
             s_hid_mouse_addr[5], s_hid_mouse_addr[4], s_hid_mouse_addr[3],
             s_hid_mouse_addr[2], s_hid_mouse_addr[1], s_hid_mouse_addr[0]);
    hidd_start_advertise();
}

static bool real_hid_mouse_init(void)
{
    s_host_synced = false;
    s_hidd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    esp_log_level_set("NimBLE", ESP_LOG_WARN);

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HIDD nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ble_store_config_init();
    ble_hs_cfg.sync_cb = hidd_on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    s_mouse_hidd_cfg.device_name = s_hid_mouse_name;
    err = esp_hidd_dev_init(&s_mouse_hidd_cfg, ESP_HID_TRANSPORT_BLE, hidd_event_cb, &s_hidd_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_hidd_dev_init failed: %s", esp_err_to_name(err));
        (void)nimble_port_deinit();
        return false;
    }

    /* Chamar DEPOIS de esp_hidd_dev_init(), pois nimble_hidd chama ble_svc_gap_init() */
    (void)ble_svc_gap_device_name_set(s_hid_mouse_name);
    (void)ble_svc_gap_device_appearance_set(ESP_HID_APPEARANCE_MOUSE);
    (void)esp_hidd_dev_battery_set(s_hidd_dev, 100);

    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "Exclusive BLE HID Mouse started ('%s')", s_hid_mouse_name);
    return true;
}

static void real_hid_mouse_deinit(void)
{
    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }
    if (s_hidd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_hidd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_hidd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (s_hidd_dev != NULL) {
        (void)esp_hidd_dev_deinit(s_hidd_dev);
        s_hidd_dev = NULL;
    }
    int rc = nimble_port_stop();
    if (rc == 0) {
        esp_err_t err = nimble_port_deinit();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "HIDD nimble_port_deinit returned %s", esp_err_to_name(err));
        }
    }
    s_host_synced = false;
    ESP_LOGI(TAG, "Exclusive BLE HID Mouse stopped");
}
#else
static bool real_hid_mouse_init(void) { return true; }
static void real_hid_mouse_deinit(void) {}
#endif

static bool ensure_stack_active_locked(void)
{
    if (s_active) {
        return true;
    }
    bool ok = s_has_custom_ops && s_custom_ops.init_stack != NULL
                  ? s_custom_ops.init_stack()
                  : real_init_stack();
    if (ok) {
        s_active = true;
    }
    return ok;
}

static bool prepare_deinit_locked(void)
{
    if (!s_active || has_any_stack_hold_locked()) {
        return false;
    }
    s_deiniting = true;
    s_active = false;
    s_scanning = false;
    s_connected = false;
    s_device_count = 0;
    return true;
}

static void finish_deinit_unlocked(bool do_deinit)
{
    if (!do_deinit) {
        return;
    }
    if (s_has_custom_ops && s_custom_ops.deinit_stack != NULL) {
        s_custom_ops.deinit_stack();
    } else {
        real_deinit_stack();
    }
    s_deiniting = false;
}

void ble_service_register_callbacks(const ble_service_callbacks_t *callbacks)
{
    lock_ble();
    if (callbacks != NULL) {
        s_cbs = *callbacks;
    } else {
        memset(&s_cbs, 0, sizeof(s_cbs));
    }
    unlock_ble();
}

void ble_service_set_scan_callbacks(void (*on_scan_list_update)(void),
                                    void (*on_status_update)(const char *status))
{
    lock_ble();
    s_cbs.on_scan_list_update = on_scan_list_update;
    s_cbs.on_status_update = on_status_update;
    unlock_ble();
}

void ble_service_set_ops(const ble_service_ops_t *ops)
{
    lock_ble();
    if (ops != NULL) {
        s_custom_ops = *ops;
        s_has_custom_ops = true;
    } else {
        memset(&s_custom_ops, 0, sizeof(s_custom_ops));
        s_has_custom_ops = false;
    }
    unlock_ble();
}

void ble_service_reset_for_test(void)
{
    bool do_deinit = false;
    lock_ble();
    if (s_active) {
        s_refcount = 0;
        s_auto_reconnect_active = false;
        s_phone_server_enabled = false;
        s_obd_active = false;
        memset(s_hid_slots, 0, sizeof(s_hid_slots));
        do_deinit = prepare_deinit_locked();
    }
    unlock_ble();
    finish_deinit_unlocked(do_deinit);

    lock_ble();
    s_refcount = 0;
    s_active = false;
    s_scanning = false;
    s_connected = false;
    s_auto_reconnect_active = false;
    s_pending_deinit = false;
    s_deiniting = false;
    s_last_reconnect_ms = 0U;
    s_device_count = 0;
    memset(s_devices, 0, sizeof(s_devices));
    memset(s_hid_slots, 0, sizeof(s_hid_slots));
    memset(&s_cbs, 0, sizeof(s_cbs));
    memset(&s_phone_cbs, 0, sizeof(s_phone_cbs));
    s_phone_server_enabled = false;
    s_phone_connected = false;
    s_phone_wifi_subscribed = false;
    snprintf(s_phone_wifi_payload, sizeof(s_phone_wifi_payload), "IDLE");
    s_phone_obd_subscribed = false;
    s_phone_car_event_subscribed = false;
    s_wake_active = false;
    s_wake_seq = 0U;
    s_wake_expires_ms = 0U;
    s_hid_mouse_active = false;
    s_hid_mouse_state = BLE_HID_MOUSE_OFF;
    memset(&s_hid_mouse_cfg, 0, sizeof(s_hid_mouse_cfg));
    s_saved_phone_server_enabled = false;
    s_saved_auto_reconnect_active = false;
    s_hid_mouse_send_hook = NULL;
    memset(&s_obd_cfg, 0, sizeof(s_obd_cfg));
    s_obd_active = false;
    s_obd_connecting = false;
    s_obd_ready = false;
    s_obd_paused_for_wifi = false;
    s_obd_reconnect_attempt = 0U;
    s_obd_reconnect_pending = false;
    s_obd_reconnect_due_ms = 0U;
    s_obd_disc_start_ms = 0U;
    s_last_tick_ms = 0U;
    memset(s_last_connected_mac, 0, sizeof(s_last_connected_mac));
    s_has_last_connected_mac = false;
    memset(&s_custom_ops, 0, sizeof(s_custom_ops));
    s_has_custom_ops = false;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
#endif
    unlock_ble();
}

bool ble_service_acquire(void)
{
    lock_ble();
    if (s_hid_mouse_active) {
        s_refcount++;
        unlock_ble();
        ESP_LOGW(TAG, "BLE acquired while HID mouse mode active (deferred)");
        return true;
    }
    if (!ensure_stack_active_locked()) {
        unlock_ble();
        return false;
    }
    s_refcount++;
    int rc = s_refcount;
    unlock_ble();
    ESP_LOGI(TAG, "BLE acquired (refcount=%d)", rc);
    return true;
}

void ble_service_release(void)
{
    lock_ble();
    if (s_refcount <= 0) {
        unlock_ble();
        return;
    }
    s_refcount--;
    int rc = s_refcount;
    bool do_deinit = prepare_deinit_locked();
    unlock_ble();
    finish_deinit_unlocked(do_deinit);
    ESP_LOGI(TAG, "BLE released (refcount=%d)", rc);
}

int ble_service_get_refcount(void)
{
    return s_refcount;
}

bool ble_service_is_active(void)
{
    return s_active;
}

bool ble_service_start_scan(void)
{
    lock_ble();
    if (s_hid_mouse_active) {
        unlock_ble();
        return false;
    }
    if (!s_active) {
        unlock_ble();
        ESP_LOGW(TAG, "start_scan ignored: BLE not acquired");
        return false;
    }
    s_device_count = 0;
    bool ok = s_has_custom_ops && s_custom_ops.start_scan != NULL
                  ? s_custom_ops.start_scan()
                  : real_start_scan();
    s_scanning = ok;
    unlock_ble();
    notify_list();
    return ok;
}

void ble_service_stop_scan(void)
{
    lock_ble();
    if (!s_scanning) {
        unlock_ble();
        return;
    }
    if (s_has_custom_ops && s_custom_ops.stop_scan != NULL) {
        s_custom_ops.stop_scan();
    } else {
        real_stop_scan();
    }
    s_scanning = false;
    unlock_ble();
}

bool ble_service_connect_mac(const uint8_t mac[6])
{
    if (mac == NULL || !s_active) {
        return false;
    }
    ble_service_stop_scan();

    uint8_t addr_type = 0;
    bool is_hid = false;
    bool is_obd_name = false;
    ble_hid_type_t htype = BLE_HID_TYPE_NONE;
    lock_ble();
    for (int i = 0; i < s_device_count; i++) {
        if (memcmp(s_devices[i].mac, mac, 6) == 0) {
            addr_type = s_devices[i].addr_type;
            is_hid = s_devices[i].is_hid;
            htype = s_devices[i].hid_type;
            is_obd_name = ble_service_is_obd_device_name(s_devices[i].name);
            break;
        }
    }
    unlock_ble();

    if (is_hid) {
        return ble_service_connect_hid(mac, addr_type, htype);
    }

    lock_ble();
    s_obd_manual_connecting = is_obd_name;
    bool ok = s_has_custom_ops && s_custom_ops.connect_mac != NULL
                  ? s_custom_ops.connect_mac(mac, addr_type)
                  : real_connect_mac(mac, addr_type);
    if (!ok) {
        s_obd_manual_connecting = false;
    }
    unlock_ble();
    return ok;
}

void ble_service_disconnect(void)
{
    lock_ble();
    if (!s_active) {
        unlock_ble();
        return;
    }
    if (s_has_custom_ops && s_custom_ops.disconnect != NULL) {
        s_custom_ops.disconnect();
    } else {
        real_disconnect();
    }
    unlock_ble();
}

bool ble_service_connect_hid(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint)
{
    if (mac == NULL || s_hid_mouse_active) {
        return false;
    }
    ble_service_stop_scan();

    char name_buf[BLE_SERVICE_MAX_NAME_LEN] = {0};
    lock_ble();
    if (!ensure_stack_active_locked()) {
        unlock_ble();
        return false;
    }

    int existing = find_hid_slot_by_mac_locked(mac);
    if (existing >= 0) {
        unlock_ble();
        return true;
    }
    if (count_hid_slots_locked(false) >= BLE_HID_MAX_CONNECTIONS) {
        unlock_ble();
        notify_status("Limite: 2 HID simultaneos");
        return false;
    }

    for (int i = 0; i < s_device_count; i++) {
        if (memcmp(s_devices[i].mac, mac, 6) == 0) {
            snprintf(name_buf, BLE_SERVICE_MAX_NAME_LEN, "%s", s_devices[i].name);
            break;
        }
    }

    int slot = alloc_hid_slot_locked(mac, addr_type, hint == BLE_HID_TYPE_NONE ? BLE_HID_TYPE_COMBO : hint, name_buf);
    if (slot < 0) {
        unlock_ble();
        return false;
    }
    s_hid_slots[slot].connecting = true;
    bool ok = s_has_custom_ops && s_custom_ops.connect_hid != NULL
                  ? s_custom_ops.connect_hid(mac, addr_type, s_hid_slots[slot].hid_type)
                  : real_connect_hid(mac, addr_type, s_hid_slots[slot].hid_type);
    bool do_deinit = false;
    if (!ok) {
        memset(&s_hid_slots[slot], 0, sizeof(hid_slot_t));
        do_deinit = prepare_deinit_locked();
    } else if (s_has_custom_ops && s_custom_ops.connect_hid != NULL) {
        s_hid_slots[slot].connected = true;
        s_hid_slots[slot].connecting = false;
        s_connected = true;
        save_paired_hid_entry(mac, addr_type, s_hid_slots[slot].hid_type, s_hid_slots[slot].name);
    }
    unlock_ble();
    finish_deinit_unlocked(do_deinit);
    notify_hid_state();
    return ok;
}

void ble_service_disconnect_hid(const uint8_t mac[6])
{
    if (mac == NULL) {
        return;
    }
    lock_ble();
    if (!s_active) {
        unlock_ble();
        return;
    }
    if (s_has_custom_ops && s_custom_ops.disconnect_hid != NULL) {
        s_custom_ops.disconnect_hid(mac);
        int idx = find_hid_slot_by_mac_locked(mac);
        if (idx >= 0) {
            memset(&s_hid_slots[idx], 0, sizeof(hid_slot_t));
        }
        s_connected = (count_hid_slots_locked(true) > 0);
        bool do_deinit = prepare_deinit_locked();
        unlock_ble();
        finish_deinit_unlocked(do_deinit);
        notify_hid_state();
        return;
    }
    unlock_ble();
    real_disconnect_hid(mac);
}

int ble_service_get_connected_hid_count(void)
{
    lock_ble();
    int n = count_hid_slots_locked(true);
    unlock_ble();
    return n;
}

bool ble_service_is_mouse_connected(void)
{
    lock_ble();
    bool mouse = false;
    for (int i = 0; i < BLE_HID_MAX_CONNECTIONS; i++) {
        if (s_hid_slots[i].in_use && s_hid_slots[i].connected &&
            (s_hid_slots[i].hid_type == BLE_HID_TYPE_MOUSE ||
             s_hid_slots[i].hid_type == BLE_HID_TYPE_COMBO)) {
            mouse = true;
            break;
        }
    }
    unlock_ble();
    return mouse;
}

bool ble_service_is_mac_connected(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    lock_ble();
    int idx = find_hid_slot_by_mac_locked(mac);
    bool conn = (idx >= 0 && s_hid_slots[idx].connected);
    unlock_ble();
    return conn;
}

int ble_service_get_paired_hids(system_paired_hid_t *out_list, int max_items)
{
    return system_config_load_paired_hids(out_list, max_items);
}

bool ble_service_forget_paired_hid(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    if (ble_service_is_mac_connected(mac)) {
        ble_service_disconnect_hid(mac);
    }
    bool removed = system_config_remove_paired_hid(mac);
    if (removed) {
        system_paired_hid_t list[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
        if (system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS) == 0) {
            lock_ble();
            s_auto_reconnect_active = false;
            bool do_deinit = prepare_deinit_locked();
            unlock_ble();
            finish_deinit_unlocked(do_deinit);
        }
        notify_hid_state();
    }
    return removed;
}

bool ble_service_set_auto_reconnect(bool enabled)
{
    bool ok = system_config_save_hid_auto_reconnect(enabled);
    if (!enabled) {
        lock_ble();
        s_auto_reconnect_active = false;
        bool do_deinit = prepare_deinit_locked();
        unlock_ble();
        finish_deinit_unlocked(do_deinit);
    }
    return ok;
}

bool ble_service_get_auto_reconnect(void)
{
    return system_config_load_hid_auto_reconnect(false);
}

bool ble_service_boot_auto_reconnect(void)
{
    if (!system_config_load_hid_auto_reconnect(false)) {
        return false;
    }
    system_paired_hid_t list[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
    int count = system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS);
    if (count <= 0) {
        return false;
    }

    lock_ble();
    s_auto_reconnect_active = true;
    bool ok = ensure_stack_active_locked();
    unlock_ble();
    if (!ok) {
        return false;
    }

    int target = count < BLE_HID_MAX_CONNECTIONS ? count : BLE_HID_MAX_CONNECTIONS;
    for (int i = 0; i < target; i++) {
        (void)ble_service_connect_hid(list[i].mac, list[i].addr_type, (ble_hid_type_t)list[i].hid_type);
    }
    return true;
}

void ble_service_tick(uint32_t now_ms)
{
    s_last_tick_ms = now_ms;

    if (s_hid_mouse_active) {
        return;
    }

    if (s_pending_deinit) {
        bool do_deinit = false;
        lock_ble();
        if (s_pending_deinit) {
            s_pending_deinit = false;
            do_deinit = prepare_deinit_locked();
        }
        unlock_ble();
        finish_deinit_unlocked(do_deinit);
    }

    if (s_wake_active && s_wake_expires_ms != 0U &&
        (int32_t)(now_ms - s_wake_expires_ms) >= 0) {
        s_wake_active = false;
        s_wake_expires_ms = 0U;
        real_refresh_advertise();
    }

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_obd_active && s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE &&
        !s_obd_ready && s_obd_disc_start_ms != 0U &&
        (uint32_t)(now_ms - s_obd_disc_start_ms) >= OBD_GATT_DISC_TMO_MS) {
        ESP_LOGW(TAG, "OBD2 GATT discovery timeout; terminating zombie connection");
        s_obd_disc_start_ms = 0U;
        (void)ble_gap_terminate(s_obd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }

    if (s_obd_active && s_obd_reconnect_pending && !s_obd_paused_for_wifi &&
        s_obd_conn_handle == BLE_HS_CONN_HANDLE_NONE && !s_obd_connecting && !s_scanning &&
        (int32_t)(now_ms - s_obd_reconnect_due_ms) >= 0) {
        s_obd_reconnect_pending = false;
        (void)ble_service_start_scan();
    }
#endif

    if (!s_auto_reconnect_active) {
        return;
    }
    if ((uint32_t)(now_ms - s_last_reconnect_ms) < 15000U) {
        return;
    }
    s_last_reconnect_ms = now_ms;

    if (ble_service_get_connected_hid_count() >= BLE_HID_MAX_CONNECTIONS) {
        return;
    }
    system_paired_hid_t list[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
    int count = system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS);
    for (int i = 0; i < count && ble_service_get_connected_hid_count() < BLE_HID_MAX_CONNECTIONS; i++) {
        if (!ble_service_is_mac_connected(list[i].mac)) {
            (void)ble_service_connect_hid(list[i].mac, list[i].addr_type, (ble_hid_type_t)list[i].hid_type);
        }
    }
}

bool ble_service_is_scanning(void)
{
    return s_scanning;
}

bool ble_service_is_connected(void)
{
    return s_connected;
}

int ble_service_get_discovered_devices(ble_service_device_t *out_devices, int max_devices)
{
    if (out_devices == NULL || max_devices <= 0) {
        return 0;
    }
    lock_ble();
    int n = (s_device_count < max_devices) ? s_device_count : max_devices;
    if (n > 0) {
        memcpy(out_devices, s_devices, (size_t)n * sizeof(ble_service_device_t));
    }
    unlock_ble();
    return n;
}

/* --- Servidor GATT 0xFF50 --- */

void ble_service_register_phone_callbacks(const ble_phone_callbacks_t *cbs)
{
    lock_ble();
    if (cbs != NULL) {
        s_phone_cbs = *cbs;
    } else {
        memset(&s_phone_cbs, 0, sizeof(s_phone_cbs));
    }
    unlock_ble();
}

bool ble_service_set_phone_server_enabled(bool enabled)
{
    bool do_start_adv = false;
    bool do_refresh_adv = false;
    bool do_deinit = false;

    lock_ble();
    if (s_hid_mouse_active) {
        s_saved_phone_server_enabled = enabled;
        s_phone_server_enabled = enabled;
        unlock_ble();
        return true;
    }
    if (enabled == s_phone_server_enabled) {
        unlock_ble();
        return true;
    }
    if (enabled) {
        s_phone_server_enabled = true;
        if (!ensure_stack_active_locked()) {
            s_phone_server_enabled = false;
            unlock_ble();
            return false;
        }
        do_start_adv = true;
    } else {
        s_phone_server_enabled = false;
        s_wake_active = false;
        s_wake_expires_ms = 0U;
        do_deinit = prepare_deinit_locked();
        do_refresh_adv = !do_deinit;
    }
    unlock_ble();

    if (do_start_adv) {
        real_start_advertise();
    } else if (do_refresh_adv) {
        real_refresh_advertise();
    } else if (do_deinit) {
        finish_deinit_unlocked(true);
    }
    return true;
}

bool ble_service_is_phone_server_enabled(void)
{
    return s_phone_server_enabled;
}

bool ble_service_is_phone_connected(void)
{
    return s_phone_connected;
}

bool ble_service_notify_phone_obd(const char *csv_payload)
{
    if (csv_payload == NULL || csv_payload[0] == '\0' || !s_phone_connected || !s_phone_obd_subscribed) {
        return false;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_phone_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_phone_obd_val_handle == 0) {
        return false;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(csv_payload, (uint16_t)strlen(csv_payload));
    if (om == NULL) {
        return false;
    }
    return (ble_gatts_notify_custom(s_phone_conn_handle, s_phone_obd_val_handle, om) == 0);
#else
    return true;
#endif
}

bool ble_service_set_phone_wifi_session(const char *payload)
{
    const char *src = (payload != NULL && payload[0] != '\0') ? payload : "IDLE";
    lock_ble();
    snprintf(s_phone_wifi_payload, sizeof(s_phone_wifi_payload), "%s", src);
    bool do_notify = (s_phone_connected && s_phone_wifi_subscribed);
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    uint16_t conn = s_phone_conn_handle;
    uint16_t val_h = s_phone_wifi_val_handle;
#endif
    unlock_ble();

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (do_notify && conn != BLE_HS_CONN_HANDLE_NONE && val_h != 0) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(src, (uint16_t)strlen(src));
        if (om == NULL) {
            return false;
        }
        return (ble_gatts_notify_custom(conn, val_h, om) == 0);
    }
#else
    (void)do_notify;
#endif
    return true;
}

ble_wake_result_t ble_service_trigger_phone_app_wake_ex(void)
{
    lock_ble();
    if (!s_active || !s_phone_server_enabled) {
        unlock_ble();
        return BLE_WAKE_FAILED;
    }
    s_wake_seq++;
    if (s_wake_seq == 0U) {
        s_wake_seq = 1U;
    }
    if (s_phone_connected && s_phone_car_event_subscribed) {
        if (send_phone_wake_notify()) {
            s_wake_active = false;
            s_wake_expires_ms = 0U;
            unlock_ble();
            return BLE_WAKE_SENT_GATT;
        }
    }
    s_wake_active = true;
    s_wake_expires_ms = s_last_tick_ms + PHONE_WAKE_ADV_DUR_MS;
    real_refresh_advertise();
    unlock_ble();
    return BLE_WAKE_ADVERTISING;
}

bool ble_service_trigger_phone_app_wake(void)
{
    return (ble_service_trigger_phone_app_wake_ex() != BLE_WAKE_FAILED);
}

/* --- Sessao Cliente OBD2 --- */

bool ble_service_obd_start(const ble_obd_config_t *cfg)
{
    if (cfg == NULL || s_hid_mouse_active) {
        return false;
    }
    lock_ble();
    s_obd_cfg = *cfg;
    s_obd_active = true;
    s_obd_paused_for_wifi = false;
    s_obd_reconnect_attempt = 0U;
    s_obd_reconnect_pending = false;
    if (!ensure_stack_active_locked()) {
        s_obd_active = false;
        unlock_ble();
        return false;
    }
    bool scan_now = mac_is_nonzero(s_obd_cfg.target_mac) && !s_obd_ready && !s_obd_connecting;
    unlock_ble();

    if (scan_now) {
        (void)ble_service_start_scan();
    }
    return true;
}

void ble_service_obd_stop(void)
{
    lock_ble();
    if (!s_obd_active) {
        unlock_ble();
        return;
    }
    s_obd_active = false;
    s_obd_connecting = false;
    s_obd_ready = false;
    s_obd_paused_for_wifi = false;
    s_obd_reconnect_pending = false;
    s_obd_disc_start_ms = 0U;
    memset(&s_obd_cfg, 0, sizeof(s_obd_cfg));
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_obd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_obd_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    s_obd_write_handle = 0;
    s_obd_notify_handle = 0;
    s_obd_cccd_handle = 0;
    s_obd_notif_subscribed = false;
#endif
    bool do_deinit = prepare_deinit_locked();
    unlock_ble();
    finish_deinit_unlocked(do_deinit);
}

bool ble_service_obd_is_active(void)
{
    return s_obd_active;
}

bool ble_service_obd_is_connected(void)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    return s_obd_conn_handle != BLE_HS_CONN_HANDLE_NONE;
#else
    return false;
#endif
}

bool ble_service_obd_is_ready(void)
{
    return s_obd_ready;
}

bool ble_service_obd_write(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0 || !s_obd_ready) {
        return false;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_obd_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_obd_write_handle == 0) {
        return false;
    }
    int rc = ble_gattc_write_flat(s_obd_conn_handle, s_obd_write_handle, data, (uint16_t)len, NULL, NULL);
    if (rc != 0) {
        if (s_obd_last_write_err_ms == 0U || (uint32_t)(s_last_tick_ms - s_obd_last_write_err_ms) >= 5000U) {
            s_obd_last_write_err_ms = s_last_tick_ms;
            ESP_LOGW(TAG, "OBD2 write failed: rc=%d len=%u", rc, (unsigned)len);
        }
        return false;
    }
    return true;
#else
    return true;
#endif
}

bool ble_service_get_last_connected_mac(uint8_t out_mac[6])
{
    if (out_mac == NULL || !s_has_last_connected_mac) {
        return false;
    }
    memcpy(out_mac, s_last_connected_mac, 6);
    return true;
}

void ble_service_pause_scan_for_wifi(void)
{
    s_obd_paused_for_wifi = true;
    ble_service_stop_scan();
}

void ble_service_resume_scan_after_wifi(void)
{
    s_obd_paused_for_wifi = false;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_obd_active && s_obd_conn_handle == BLE_HS_CONN_HANDLE_NONE && !s_obd_connecting) {
        (void)ble_service_start_scan();
    }
#endif
}

/* --- Modo exclusivo BLE HID Mouse (Trackpad) --- */

bool ble_service_hid_mouse_start(const ble_hid_mouse_config_t *cfg)
{
    if (cfg == NULL) {
        return false;
    }

    bool need_teardown = false;
    lock_ble();
    if (s_hid_mouse_active) {
        unlock_ble();
        return true;
    }

    s_saved_phone_server_enabled = s_phone_server_enabled;
    s_saved_auto_reconnect_active = s_auto_reconnect_active;
    s_phone_server_enabled = false;
    s_auto_reconnect_active = false;
    s_hid_mouse_cfg = *cfg;
    if (cfg->device_name != NULL && cfg->device_name[0] != '\0') {
        snprintf(s_hid_mouse_name, sizeof(s_hid_mouse_name), "%s", cfg->device_name);
    } else {
        snprintf(s_hid_mouse_name, sizeof(s_hid_mouse_name), "ESP32-S3 Trackpad");
    }
    memcpy(s_hid_mouse_addr, cfg->random_addr, 6);
    ble_service_format_static_random_addr(s_hid_mouse_addr);

    if (s_active) {
        s_deiniting = true;
        s_active = false;
        s_scanning = false;
        s_connected = false;
        s_phone_connected = false;
        s_phone_obd_subscribed = false;
        s_phone_car_event_subscribed = false;
        need_teardown = true;
    }
    s_hid_mouse_active = true;
    unlock_ble();

    if (need_teardown) {
        finish_deinit_unlocked(true);
    }

    bool ok = s_has_custom_ops ? true : real_hid_mouse_init();
    if (!ok) {
        bool restore = false;
        lock_ble();
        s_hid_mouse_active = false;
        s_hid_mouse_state = BLE_HID_MOUSE_OFF;
        s_phone_server_enabled = s_saved_phone_server_enabled;
        s_auto_reconnect_active = s_saved_auto_reconnect_active;
        restore = has_any_stack_hold_locked();
        unlock_ble();
        if (restore) {
            lock_ble();
            (void)ensure_stack_active_locked();
            unlock_ble();
        }
        return false;
    }

    notify_hid_mouse_state(BLE_HID_MOUSE_ADVERTISING);
    return true;
}

void ble_service_hid_mouse_stop(void)
{
    bool restore = false;
    lock_ble();
    if (!s_hid_mouse_active) {
        unlock_ble();
        return;
    }
    s_deiniting = true;
    unlock_ble();

    if (!s_has_custom_ops) {
        real_hid_mouse_deinit();
    }

    lock_ble();
    s_hid_mouse_active = false;
    s_hid_mouse_state = BLE_HID_MOUSE_OFF;
    s_deiniting = false;
    s_phone_server_enabled = s_saved_phone_server_enabled;
    s_auto_reconnect_active = s_saved_auto_reconnect_active;
    s_saved_phone_server_enabled = false;
    s_saved_auto_reconnect_active = false;
    restore = has_any_stack_hold_locked();
    if (restore) {
        (void)ensure_stack_active_locked();
    }
    ble_hid_mouse_config_t old_cfg = s_hid_mouse_cfg;
    memset(&s_hid_mouse_cfg, 0, sizeof(s_hid_mouse_cfg));
    unlock_ble();

    if (old_cfg.on_state_changed != NULL) {
        old_cfg.on_state_changed(BLE_HID_MOUSE_OFF);
    }
    if (restore && s_phone_server_enabled) {
        real_start_advertise();
    }
}

bool ble_service_hid_mouse_is_active(void)
{
    return s_hid_mouse_active;
}

ble_hid_mouse_state_t ble_service_hid_mouse_get_state(void)
{
    return s_hid_mouse_state;
}

bool ble_service_is_advertising(void)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_has_custom_ops) {
        return (s_hid_mouse_active ||
                (s_active && s_phone_server_enabled && !s_phone_connected));
    }
    return (s_host_synced && (ble_gap_adv_active() != 0));
#else
    return ((s_hid_mouse_active && s_hid_mouse_state != BLE_HID_MOUSE_CONNECTED) ||
            (s_active && s_phone_server_enabled && !s_phone_connected));
#endif
}

bool ble_service_hid_mouse_send(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel)
{
    if (!s_hid_mouse_active) {
        return false;
    }
    if (s_hid_mouse_send_hook != NULL) {
        s_hid_mouse_send_hook(buttons, dx, dy, wheel);
    }
    if (s_has_custom_ops) {
        return (s_hid_mouse_state == BLE_HID_MOUSE_CONNECTED);
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_hidd_dev == NULL || !esp_hidd_dev_connected(s_hidd_dev)) {
        return false;
    }
    uint8_t report[4] = {
        (uint8_t)(buttons & 0x07U),
        (uint8_t)dx,
        (uint8_t)dy,
        (uint8_t)wheel,
    };
    return (esp_hidd_dev_input_set(s_hidd_dev, 0, 0, report, sizeof(report)) == ESP_OK);
#else
    return (s_hid_mouse_state == BLE_HID_MOUSE_CONNECTED);
#endif
}

bool ble_service_hid_mouse_pair_new(void)
{
    if (!s_hid_mouse_active) {
        return false;
    }
    if (s_has_custom_ops) {
        notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
        return true;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_hidd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_hidd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
    hidd_start_advertise();
#else
    notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
#endif
    return true;
}

int ble_service_hid_mouse_forget_peers(const ble_peer_addr_t *peers, int count)
{
    if (!s_hid_mouse_active) {
        return 0;
    }
    int removed = 0;
    if (s_has_custom_ops) {
        removed = (peers != NULL && count > 0) ? count : 0;
        notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
        return removed;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_hidd_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_hidd_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    if (peers != NULL && count > 0) {
        for (int i = 0; i < count; i++) {
            ble_addr_t addr = {
                .type = peers[i].addr_type,
            };
            memcpy(addr.val, peers[i].mac, 6);
            if (ble_store_util_delete_peer(&addr) == 0) {
                removed++;
            }
        }
    }
    notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
    hidd_start_advertise();
#else
    if (peers != NULL && count > 0) {
        removed = count;
    }
    notify_hid_mouse_state(BLE_HID_MOUSE_PAIRING);
#endif
    return removed;
}

/* --- Mock helpers --- */

void ble_service_inject_mock_hid_report(ble_hid_type_t type,
                                        uint16_t report_id,
                                        const uint8_t *data,
                                        size_t len,
                                        const uint8_t mac[6])
{
    if (s_cbs.on_hid_report == NULL || data == NULL || len == 0) {
        return;
    }
    uint8_t zero[6] = {0};
    s_cbs.on_hid_report(type, report_id, data, len, mac != NULL ? mac : zero);
}

void ble_service_mock_set_hid_connected(const uint8_t mac[6],
                                        ble_hid_type_t type,
                                        const char *name,
                                        bool connected)
{
    if (mac == NULL) {
        return;
    }
    lock_ble();
    if (connected) {
        int idx = alloc_hid_slot_locked(mac, 0, type, name);
        if (idx >= 0) {
            s_hid_slots[idx].connected = true;
            s_hid_slots[idx].connecting = false;
            s_hid_slots[idx].hid_type = type;
            s_connected = true;
        }
    } else {
        int idx = find_hid_slot_by_mac_locked(mac);
        if (idx >= 0) {
            memset(&s_hid_slots[idx], 0, sizeof(hid_slot_t));
        }
        s_connected = (count_hid_slots_locked(true) > 0);
    }
    unlock_ble();
    notify_hid_state();
}

void ble_service_mock_phone_connect(bool connected)
{
    s_phone_connected = connected;
    uint8_t dummy[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01};
    if (connected && s_phone_cbs.on_phone_connected != NULL) {
        s_phone_cbs.on_phone_connected(dummy);
    } else if (!connected && s_phone_cbs.on_phone_disconnected != NULL) {
        s_phone_cbs.on_phone_disconnected();
    }
}

void ble_service_mock_inject_phone_gps(const char *payload)
{
    if (payload != NULL && s_phone_cbs.on_phone_gps_rx != NULL) {
        s_phone_cbs.on_phone_gps_rx(payload);
    }
}

void ble_service_mock_inject_phone_time(uint32_t epoch_sec)
{
    if (s_phone_cbs.on_phone_time_sync != NULL) {
        s_phone_cbs.on_phone_time_sync(epoch_sec);
    }
}

void ble_service_mock_set_hid_mouse_state(ble_hid_mouse_state_t state)
{
    if (!s_hid_mouse_active && state != BLE_HID_MOUSE_OFF) {
        return;
    }
    notify_hid_mouse_state(state);
}

void ble_service_set_hid_mouse_send_hook(ble_hid_mouse_send_hook_t hook)
{
    s_hid_mouse_send_hook = hook;
}
