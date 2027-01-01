#ifndef PHONE_SYNC_H
#define PHONE_SYNC_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "ble_service.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PHONE_GPS_MIN_DT_MS       200U
#define PHONE_GPS_MAX_GAP_MS      15000U
#define PHONE_GPS_TIMEOUT_MS      12000U
#define PHONE_GPS_MAX_VALID_KMH   300.0f
#define PHONE_SPEED_LIMIT_MIN_KMH 5U
#define PHONE_SPEED_LIMIT_MAX_KMH 200U
#define PHONE_RADAR_DIST_MAX_M    5000U

typedef enum {
    PHONE_GPS_DISCONNECTED = 0,
    PHONE_GPS_CONNECTED_NO_FIX = 1,
    PHONE_GPS_VALID = 2,
} phone_gps_status_t;

typedef int (*phone_sync_telemetry_provider_t)(char *buf, size_t max_len);

typedef struct {
    void (*on_connection_changed)(bool connected);
    void (*on_time_sync)(uint32_t epoch_sec);
    void (*on_gps_payload)(const char *raw_payload, phone_gps_status_t status, float speed_kmh);
} phone_sync_observer_t;

void phone_sync_register_observer(const phone_sync_observer_t *obs);

/* Controle sob demanda (refcount + toggle persistente de boot em NVS) */
bool phone_sync_acquire(void);
void phone_sync_release(void);
int phone_sync_get_refcount(void);
bool phone_sync_is_active(void);

bool phone_sync_boot_init(void);
bool phone_sync_set_boot_enabled(bool enabled);
bool phone_sync_get_boot_enabled(void);

bool phone_sync_is_connected(void);

/* Entradas de dados / eventos (tambem usadas por testes unitarios e simulador PC) */
void phone_sync_on_connection_changed(bool connected);
void phone_sync_on_time_sync(uint32_t epoch_sec);
void phone_sync_on_gps_payload(const char *payload, uint32_t now_ms);

/* Consultas de GPS e velocidade calculada exclusivamente pelo celular */
phone_gps_status_t phone_sync_get_gps_status(uint32_t now_ms);
phone_gps_status_t phone_sync_get_gps_status_now(void);
bool phone_sync_get_speed(uint32_t now_ms, float *out_kmh);
bool phone_sync_get_speed_now(float *out_kmh);
bool phone_sync_get_speed_limit(uint32_t now_ms, uint16_t *out_limit_kmh, uint16_t *out_radar_dist_m);
bool phone_sync_get_speed_limit_now(uint16_t *out_limit_kmh, uint16_t *out_radar_dist_m);
bool phone_sync_get_coords(char *lat_out, size_t lat_sz, char *lon_out, size_t lon_sz);

/* Telemetria e wake enviados ao AutoMonitor Android */
void phone_sync_register_telemetry_provider(phone_sync_telemetry_provider_t provider);
bool phone_sync_notify_obd(const char *csv);
size_t phone_sync_format_wifi_session_payload(const char *mode,
                                              const char *ssid,
                                              const char *pin,
                                              char *out,
                                              size_t out_sz);
bool phone_sync_set_wifi_session(const char *mode, const char *ssid, const char *pin);
void phone_sync_clear_wifi_session(void);
ble_wake_result_t phone_sync_trigger_wake_ex(void);
bool phone_sync_trigger_wake(void);

void phone_sync_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* PHONE_SYNC_H */
