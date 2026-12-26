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

/* Controle sob demanda por reference counting (zero consumo quando refcount == 0 e sem HID) */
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

/* Helper para testes/simulador PC */
void ble_service_inject_mock_hid_report(ble_hid_type_t type,
                                        uint16_t report_id,
                                        const uint8_t *data,
                                        size_t len,
                                        const uint8_t mac[6]);
void ble_service_mock_set_hid_connected(const uint8_t mac[6],
                                        ble_hid_type_t type,
                                        const char *name,
                                        bool connected);

#ifdef __cplusplus
}
#endif

#endif /* BLE_SERVICE_H */
