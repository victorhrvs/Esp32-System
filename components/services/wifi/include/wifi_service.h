#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*init_stack)(void);
    void (*deinit_stack)(void);
    bool (*connect_sta)(const char *ssid, const char *password);
    void (*disconnect_sta)(void);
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

#ifdef __cplusplus
}
#endif

#endif /* WIFI_SERVICE_H */
