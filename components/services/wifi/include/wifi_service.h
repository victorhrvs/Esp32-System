#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*wifi_time_sync_cb_t)(void);

#define WIFI_SERVICE_MAX_SCAN_RESULTS 16

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool is_open;
} wifi_scan_ap_t;

typedef struct {
    bool (*init_stack)(void);
    void (*deinit_stack)(void);
    bool (*connect_sta)(const char *ssid, const char *password);
    void (*disconnect_sta)(void);
    bool (*start_softap)(const char *ssid, const char *password);
    void (*stop_softap)(void);
    bool (*get_mac)(uint8_t out_mac[6]);
    int (*scan_aps)(wifi_scan_ap_t *out_list, int max_items);
} wifi_service_ops_t;

void wifi_service_set_ops(const wifi_service_ops_t *ops);
void wifi_service_reset_for_test(void);

/* Controle sob demanda por reference counting (zero consumo quando refcount == 0) */
bool wifi_service_acquire(void);
void wifi_service_release(void);
int wifi_service_get_refcount(void);
bool wifi_service_is_active(void);

bool wifi_service_connect(const char *ssid, const char *password);
bool wifi_service_connect_known_networks(uint32_t timeout_per_net_ms);
bool wifi_service_test_connect(const char *ssid, const char *password, uint32_t timeout_ms);
int wifi_service_scan(wifi_scan_ap_t *out_list, int max_items);
void wifi_service_disconnect(void);
bool wifi_service_is_connected(void);

bool wifi_service_start_softap(const char *ssid, const char *password);
void wifi_service_stop_softap(void);
bool wifi_service_is_softap_active(void);
bool wifi_service_get_mac(uint8_t out_mac[6]);

/* Coordenacao de sincronizacao de horario (BLE prioritario + fallback SNTP via Wi-Fi) */
void wifi_service_register_time_sync_cb(wifi_time_sync_cb_t cb);
void wifi_service_unregister_time_sync_cb(wifi_time_sync_cb_t cb);
void wifi_service_notify_ble_time_synced(void);
bool wifi_service_is_ble_time_synced(void);
bool wifi_service_is_time_synced(void);
void wifi_service_start_sntp_fallback(uint32_t delay_ms);
void wifi_service_stop_sntp_fallback(void);
bool wifi_service_request_sntp_sync_now(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_SERVICE_H */
