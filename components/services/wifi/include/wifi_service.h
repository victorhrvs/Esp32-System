#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*init_stack)(void);
    void (*deinit_stack)(void);
    bool (*connect_sta)(const char *ssid, const char *password);
    void (*disconnect_sta)(void);
    bool (*start_softap)(const char *ssid, const char *password);
    void (*stop_softap)(void);
    bool (*get_mac)(uint8_t out_mac[6]);
} wifi_service_ops_t;

void wifi_service_set_ops(const wifi_service_ops_t *ops);

/* Controle sob demanda por reference counting (zero consumo quando refcount == 0) */
bool wifi_service_acquire(void);
void wifi_service_release(void);
int wifi_service_get_refcount(void);
bool wifi_service_is_active(void);

bool wifi_service_connect(const char *ssid, const char *password);
void wifi_service_disconnect(void);
bool wifi_service_is_connected(void);

bool wifi_service_start_softap(const char *ssid, const char *password);
void wifi_service_stop_softap(void);
bool wifi_service_is_softap_active(void);
bool wifi_service_get_mac(uint8_t out_mac[6]);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_SERVICE_H */
