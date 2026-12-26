#ifndef BLE_SERVICE_H
#define BLE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_SERVICE_MAX_NAME_LEN 32
#define BLE_SERVICE_MAX_DEVICES  24

typedef struct {
    char name[BLE_SERVICE_MAX_NAME_LEN];
    int rssi;
    uint8_t mac[6];
    uint8_t addr_type;
} ble_service_device_t;

typedef struct {
    void (*on_scan_list_update)(void);
    void (*on_status_update)(const char *status);
    void (*on_connected)(const uint8_t mac[6]);
    void (*on_disconnected)(void);
} ble_service_callbacks_t;

typedef struct {
    bool (*init_stack)(void);
    void (*deinit_stack)(void);
    bool (*start_scan)(void);
    void (*stop_scan)(void);
    bool (*connect_mac)(const uint8_t mac[6], uint8_t addr_type);
    void (*disconnect)(void);
} ble_service_ops_t;

void ble_service_register_callbacks(const ble_service_callbacks_t *callbacks);
void ble_service_set_ops(const ble_service_ops_t *ops);

/* Controle sob demanda por reference counting (zero consumo quando refcount == 0) */
bool ble_service_acquire(void);
void ble_service_release(void);
int ble_service_get_refcount(void);
bool ble_service_is_active(void);

bool ble_service_start_scan(void);
void ble_service_stop_scan(void);
bool ble_service_connect_mac(const uint8_t mac[6]);
void ble_service_disconnect(void);

bool ble_service_is_scanning(void);
bool ble_service_is_connected(void);
int ble_service_get_discovered_devices(ble_service_device_t *out_devices, int max_devices);

#ifdef __cplusplus
}
#endif

#endif /* BLE_SERVICE_H */
