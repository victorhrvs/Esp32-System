#include "ble_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "ble_service";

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
static uint32_t s_last_reconnect_ms = 0U;
static ble_service_callbacks_t s_cbs = {0};
static ble_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

static ble_service_device_t s_devices[BLE_SERVICE_MAX_DEVICES];
static int s_device_count = 0;
static hid_slot_t s_hid_slots[BLE_HID_MAX_CONNECTIONS];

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
    return false;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_hidh.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

extern void ble_store_config_init(void);

static SemaphoreHandle_t s_ble_mutex = NULL;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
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
            s_connected = (count_hid_slots_locked(true) > 0) || (s_conn_handle != BLE_HS_CONN_HANDLE_NONE);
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
                ESP_LOGI(TAG, "No active refs/HIDs left; scheduling deferred NimBLE deinit");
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
    if (event->type == BLE_GAP_EVENT_PASSKEY_ACTION) {
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            struct ble_sm_io pkey = {0};
            pkey.action = BLE_SM_IOACT_DISP;
            pkey.passkey = (esp_random() % 900000U) + 100000U;
            struct ble_gap_conn_desc desc;
            uint8_t mac[6] = {0};
            if (ble_gap_conn_find(event->passkey.conn_handle, &desc) == 0) {
                memcpy(mac, desc.peer_id_addr.val, 6);
            }
            (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
            ESP_LOGI(TAG, "Passkey display requested: %06lu", (unsigned long)pkey.passkey);
            if (s_cbs.on_passkey_display != NULL) {
                s_cbs.on_passkey_display(pkey.passkey, mac);
            }
        }
    } else if (event->type == BLE_GAP_EVENT_ENC_CHANGE) {
        if (s_cbs.on_passkey_clear != NULL) {
            s_cbs.on_passkey_clear();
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

    ESP_LOGI(TAG, "Opening BLE HID %02X:%02X:%02X:%02X:%02X:%02X (type=%u)",
             req->mac[0], req->mac[1], req->mac[2], req->mac[3], req->mac[4], req->mac[5],
             (unsigned)req->addr_type);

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

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg);

static void ble_on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0) {
        ESP_LOGE(TAG, "Failed to ensure BLE address");
        return;
    }
    s_host_synced = true;
    ESP_LOGI(TAG, "NimBLE host synced");
    if (s_pending_scan) {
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

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ble_store_config_init();
    (void)ble_svc_gap_device_name_set("ESP32S3-System");
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;

    esp_hidh_config_t hidh_cfg = {
        .callback = hidh_event_cb,
        .event_stack_size = 4096,
        .callback_arg = NULL,
    };
    err = esp_hidh_init(&hidh_cfg);
    if (err == ESP_OK) {
        s_hidh_inited = true;
        /* esp_ble_hidh_init overrides sm_io_cap to KEYBOARD_ONLY; set DISPLAY_ONLY for 6-digit passkey popup */
        ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
        ble_hs_cfg.sm_bonding = 1;
        ble_hs_cfg.sm_sc = 1;
    } else {
        ESP_LOGW(TAG, "esp_hidh_init failed: %s", esp_err_to_name(err));
    }

    if (!s_gap_listener_reg) {
        if (ble_gap_event_listener_register(&s_gap_listener, ble_gap_listener_cb, NULL) == 0) {
            s_gap_listener_reg = true;
        }
    }

    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "NimBLE stack + HID Host initialized on demand");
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
    } else {
        ESP_LOGW(TAG, "nimble_port_stop rc=%d", rc);
    }

    if (s_hidh_inited) {
        (void)esp_hidh_deinit();
        s_hidh_inited = false;
    }

    s_host_synced = false;
    s_pending_scan = false;
    s_connected = false;
    ESP_LOGI(TAG, "NimBLE stack released");
}

static bool real_start_scan(void)
{
    if (!s_host_synced) {
        s_pending_scan = true;
        notify_status("Inicializando Bluetooth...");
        return true;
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
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: {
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
            unlock_ble();
            notify_status("Busca concluida");
            return 0;

        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                struct ble_gap_conn_desc desc;
                uint8_t mac[6] = {0};
                if (ble_gap_conn_find(event->connect.conn_handle, &desc) == 0) {
                    memcpy(mac, desc.peer_id_addr.val, 6);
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
                s_connected = (count_hid_slots_locked(true) > 0);
                s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                unlock_ble();
                notify_status("Falha na conexao");
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            lock_ble();
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_connected = (count_hid_slots_locked(true) > 0);
            unlock_ble();
            notify_status("Desconectado");
            if (s_cbs.on_disconnected != NULL && !s_connected) {
                s_cbs.on_disconnected();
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
static void real_deinit_stack(void) {}
static bool real_start_scan(void)
{
    notify_status("Buscando dispositivos...");
    return true;
}
static void real_stop_scan(void) {}
static bool real_connect_mac(const uint8_t mac[6], uint8_t addr_type)
{
    (void)addr_type;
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

static void maybe_deinit_stack_locked(void)
{
    if (!s_active || has_any_stack_hold_locked()) {
        return;
    }
    if (s_has_custom_ops && s_custom_ops.deinit_stack != NULL) {
        s_custom_ops.deinit_stack();
    } else {
        real_deinit_stack();
    }
    s_active = false;
    s_scanning = false;
    s_connected = false;
    s_device_count = 0;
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
    lock_ble();
    s_refcount = 0;
    s_active = false;
    s_scanning = false;
    s_connected = false;
    s_auto_reconnect_active = false;
    s_pending_deinit = false;
    s_last_reconnect_ms = 0U;
    s_device_count = 0;
    memset(s_devices, 0, sizeof(s_devices));
    memset(s_hid_slots, 0, sizeof(s_hid_slots));
    memset(&s_cbs, 0, sizeof(s_cbs));
    memset(&s_custom_ops, 0, sizeof(s_custom_ops));
    s_has_custom_ops = false;
    unlock_ble();
}

bool ble_service_acquire(void)
{
    lock_ble();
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
    maybe_deinit_stack_locked();
    unlock_ble();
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
    ble_hid_type_t htype = BLE_HID_TYPE_NONE;
    lock_ble();
    for (int i = 0; i < s_device_count; i++) {
        if (memcmp(s_devices[i].mac, mac, 6) == 0) {
            addr_type = s_devices[i].addr_type;
            is_hid = s_devices[i].is_hid;
            htype = s_devices[i].hid_type;
            break;
        }
    }
    unlock_ble();

    if (is_hid) {
        return ble_service_connect_hid(mac, addr_type, htype);
    }

    lock_ble();
    bool ok = s_has_custom_ops && s_custom_ops.connect_mac != NULL
                  ? s_custom_ops.connect_mac(mac, addr_type)
                  : real_connect_mac(mac, addr_type);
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
    if (mac == NULL) {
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
        ESP_LOGW(TAG, "HID limit reached (%d)", BLE_HID_MAX_CONNECTIONS);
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
    if (!ok) {
        memset(&s_hid_slots[slot], 0, sizeof(hid_slot_t));
        maybe_deinit_stack_locked();
    } else if (s_has_custom_ops && s_custom_ops.connect_hid != NULL) {
        s_hid_slots[slot].connected = true;
        s_hid_slots[slot].connecting = false;
        s_connected = true;
        save_paired_hid_entry(mac, addr_type, s_hid_slots[slot].hid_type, s_hid_slots[slot].name);
    }
    unlock_ble();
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
        maybe_deinit_stack_locked();
        unlock_ble();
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
            maybe_deinit_stack_locked();
            unlock_ble();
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
        maybe_deinit_stack_locked();
        unlock_ble();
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
    if (s_pending_deinit) {
        lock_ble();
        if (s_pending_deinit) {
            s_pending_deinit = false;
            maybe_deinit_stack_locked();
        }
        unlock_ble();
    }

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
