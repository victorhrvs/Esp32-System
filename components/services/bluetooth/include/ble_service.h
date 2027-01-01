#ifndef BLE_SERVICE_H
#define BLE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "system_config_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_SERVICE_MAX_NAME_LEN 32
#define BLE_SERVICE_MAX_DEVICES  24
#define BLE_HID_MAX_CONNECTIONS  2

typedef enum {
    BLE_HID_TYPE_NONE = 0,
    BLE_HID_TYPE_KEYBOARD = 1,
    BLE_HID_TYPE_MOUSE = 2,
    BLE_HID_TYPE_GAMEPAD = 3,
    BLE_HID_TYPE_COMBO = 4,
} ble_hid_type_t;

typedef struct {
    char name[BLE_SERVICE_MAX_NAME_LEN];
    int rssi;
    uint8_t mac[6];
    uint8_t addr_type;
    bool is_hid;
    ble_hid_type_t hid_type;
} ble_service_device_t;

typedef struct {
    void (*on_scan_list_update)(void);
    void (*on_status_update)(const char *status);
    void (*on_connected)(const uint8_t mac[6]);
    void (*on_disconnected)(void);
    void (*on_passkey_display)(uint32_t passkey, const uint8_t mac[6]);
    void (*on_passkey_clear)(void);
    void (*on_hid_report)(ble_hid_type_t type,
                          uint16_t report_id,
                          const uint8_t *data,
                          size_t len,
                          const uint8_t mac[6]);
    void (*on_hid_state_changed)(void);
} ble_service_callbacks_t;

/* Callbacks do servidor GATT 0xFF50 (AutoMonitor Android companion) */
typedef struct {
    void (*on_phone_connected)(const uint8_t mac[6]);
    void (*on_phone_disconnected)(void);
    void (*on_phone_time_sync)(uint32_t epoch_sec);
    void (*on_phone_gps_rx)(const char *payload);
    int (*on_phone_obd_read)(char *buf, size_t max_len);
} ble_phone_callbacks_t;

/* Configuracao da sessao cliente GATT OBD2 (ELM327 BLE) */
typedef struct {
    uint8_t target_mac[6];
    uint32_t passkey;
    void (*on_obd_connected)(const uint8_t mac[6]);
    void (*on_obd_ready)(void);
    void (*on_obd_disconnected)(void);
    void (*on_obd_notify)(const uint8_t *data, size_t len);
} ble_obd_config_t;

/* Modo exclusivo BLE HID Peripheral (Trackpad / Mouse, servico 0x1812) */
typedef enum {
    BLE_HID_MOUSE_OFF = 0,
    BLE_HID_MOUSE_ADVERTISING,
    BLE_HID_MOUSE_PAIRING,
    BLE_HID_MOUSE_CONNECTED
} ble_hid_mouse_state_t;

typedef struct {
    uint8_t mac[6];
    uint8_t addr_type;
} ble_peer_addr_t;

typedef struct {
    const char *device_name;
    uint8_t random_addr[6];
    void (*on_state_changed)(ble_hid_mouse_state_t state);
    void (*on_host_bonded)(const uint8_t mac[6], uint8_t addr_type);
} ble_hid_mouse_config_t;

typedef void (*ble_hid_mouse_send_hook_t)(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel);

typedef struct {
    bool (*init_stack)(void);
    void (*deinit_stack)(void);
    bool (*start_scan)(void);
    void (*stop_scan)(void);
    bool (*connect_mac)(const uint8_t mac[6], uint8_t addr_type);
    void (*disconnect)(void);
    bool (*connect_hid)(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint);
    void (*disconnect_hid)(const uint8_t mac[6]);
} ble_service_ops_t;

void ble_service_register_callbacks(const ble_service_callbacks_t *callbacks);
void ble_service_set_scan_callbacks(void (*on_scan_list_update)(void),
                                    void (*on_status_update)(const char *status));
void ble_service_set_ops(const ble_service_ops_t *ops);
void ble_service_reset_for_test(void);

/* Controle sob demanda por reference counting (zero consumo quando refcount == 0 e sem holds) */
bool ble_service_acquire(void);
void ble_service_release(void);
int ble_service_get_refcount(void);
bool ble_service_is_active(void);

bool ble_service_start_scan(void);
void ble_service_stop_scan(void);
bool ble_service_connect_mac(const uint8_t mac[6]);
void ble_service_disconnect(void);

/* Gerenciamento BLE HID (HOGP) - ate BLE_HID_MAX_CONNECTIONS simultaneos */
bool ble_service_connect_hid(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint);
void ble_service_disconnect_hid(const uint8_t mac[6]);
int ble_service_get_connected_hid_count(void);
bool ble_service_is_mouse_connected(void);
bool ble_service_is_mac_connected(const uint8_t mac[6]);

int ble_service_get_paired_hids(system_paired_hid_t *out_list, int max_items);
bool ble_service_forget_paired_hid(const uint8_t mac[6]);
bool ble_service_set_auto_reconnect(bool enabled);
bool ble_service_get_auto_reconnect(void);
bool ble_service_boot_auto_reconnect(void);
void ble_service_tick(uint32_t now_ms);

bool ble_service_is_scanning(void);
bool ble_service_is_connected(void);
int ble_service_get_discovered_devices(ble_service_device_t *out_devices, int max_devices);

/* Servidor GATT 0xFF50 para smartphone Android (AutoMonitor) */
typedef enum {
    BLE_WAKE_FAILED = 0,
    BLE_WAKE_SENT_GATT = 1,
    BLE_WAKE_ADVERTISING = 2,
} ble_wake_result_t;

void ble_service_register_phone_callbacks(const ble_phone_callbacks_t *cbs);
bool ble_service_set_phone_server_enabled(bool enabled);
bool ble_service_is_phone_server_enabled(void);
bool ble_service_is_phone_connected(void);
bool ble_service_notify_phone_obd(const char *csv_payload);
bool ble_service_set_phone_wifi_session(const char *payload);
ble_wake_result_t ble_service_trigger_phone_app_wake_ex(void);
bool ble_service_trigger_phone_app_wake(void);

/* Sessao cliente GATT OBD2 (ELM327) */
bool ble_service_obd_start(const ble_obd_config_t *cfg);
void ble_service_obd_stop(void);
bool ble_service_obd_is_active(void);
bool ble_service_obd_is_connected(void);
bool ble_service_obd_is_ready(void);
bool ble_service_obd_write(const uint8_t *data, size_t len);
bool ble_service_get_last_connected_mac(uint8_t out_mac[6]);
void ble_service_pause_scan_for_wifi(void);
void ble_service_resume_scan_after_wifi(void);

/* Modo exclusivo BLE HID Mouse (Trackpad) - pausa modo normal e restaura no stop */
bool ble_service_hid_mouse_start(const ble_hid_mouse_config_t *cfg);
void ble_service_hid_mouse_stop(void);
bool ble_service_hid_mouse_is_active(void);
ble_hid_mouse_state_t ble_service_hid_mouse_get_state(void);
bool ble_service_hid_mouse_send(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel);
bool ble_service_hid_mouse_pair_new(void);
int ble_service_hid_mouse_forget_peers(const ble_peer_addr_t *peers, int count);
bool ble_service_is_advertising(void);

/* Helpers puros testaveis */
uint32_t ble_service_calc_reconnect_delay_ms(uint8_t attempt);
size_t ble_service_format_wake_payload(bool active, uint8_t seq, char *out_buf, size_t out_size);
void ble_service_build_wake_svc_data(bool active, uint8_t seq, uint8_t out_data[4]);
bool ble_service_parse_time_payload(const uint8_t *data, size_t len, uint32_t *out_epoch);
void ble_service_format_static_random_addr(uint8_t addr[6]);
bool ble_service_is_obd_device_name(const char *name);

/* Helpers para testes/simulador PC */
void ble_service_inject_mock_hid_report(ble_hid_type_t type,
                                        uint16_t report_id,
                                        const uint8_t *data,
                                        size_t len,
                                        const uint8_t mac[6]);
void ble_service_mock_set_hid_connected(const uint8_t mac[6],
                                        ble_hid_type_t type,
                                        const char *name,
                                        bool connected);
void ble_service_mock_phone_connect(bool connected);
void ble_service_mock_inject_phone_gps(const char *payload);
void ble_service_mock_inject_phone_time(uint32_t epoch_sec);
void ble_service_mock_set_hid_mouse_state(ble_hid_mouse_state_t state);
void ble_service_set_hid_mouse_send_hook(ble_hid_mouse_send_hook_t hook);

#ifdef __cplusplus
}
#endif

#endif /* BLE_SERVICE_H */
