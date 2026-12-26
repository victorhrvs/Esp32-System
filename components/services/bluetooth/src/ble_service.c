#include "ble_service.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"

static const char *TAG = "ble_service";

static int s_refcount = 0;
static bool s_active = false;
static bool s_scanning = false;
static bool s_connected = false;
static ble_service_callbacks_t s_cbs = {0};
static ble_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

static ble_service_device_t s_devices[BLE_SERVICE_MAX_DEVICES];
static int s_device_count = 0;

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

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"

static SemaphoreHandle_t s_ble_mutex = NULL;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile bool s_host_synced = false;
static volatile bool s_pending_scan = false;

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
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return false;
    }

    (void)ble_svc_gap_device_name_set("ESP32S3-System");
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;

    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "NimBLE stack initialized on demand");
    return true;
}

static void real_deinit_stack(void)
{
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (s_scanning) {
        (void)ble_gap_disc_cancel();
        s_scanning = false;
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
            } else if (s_device_count < BLE_SERVICE_MAX_DEVICES) {
                ble_service_device_t *d = &s_devices[s_device_count++];
                memcpy(d->mac, event->disc.addr.val, 6);
                d->addr_type = event->disc.addr.type;
                d->rssi = event->disc.rssi;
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
                s_connected = false;
                s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                unlock_ble();
                notify_status("Falha na conexao");
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            lock_ble();
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_connected = false;
            unlock_ble();
            notify_status("Desconectado");
            if (s_cbs.on_disconnected != NULL) {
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
    s_connected = false;
    notify_status("Desconectado");
    if (s_cbs.on_disconnected != NULL) {
        s_cbs.on_disconnected();
    }
}
#endif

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

bool ble_service_acquire(void)
{
    lock_ble();
    if (s_refcount == 0) {
        bool ok = s_has_custom_ops && s_custom_ops.init_stack != NULL
                      ? s_custom_ops.init_stack()
                      : real_init_stack();
        if (!ok) {
            unlock_ble();
            return false;
        }
        s_active = true;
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
    if (s_refcount == 0) {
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
    lock_ble();
    for (int i = 0; i < s_device_count; i++) {
        if (memcmp(s_devices[i].mac, mac, 6) == 0) {
            addr_type = s_devices[i].addr_type;
            break;
        }
    }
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
