#ifndef OTA_SERVICE_H
#define OTA_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OTA_EXPECTED_PROJECT_NAME   "esp32s3_system"
#if defined(CONFIG_IDF_TARGET_ESP32C6)
#define OTA_EXPECTED_CHIP_ID        0x000DU
#else
#define OTA_EXPECTED_CHIP_ID        0x0009U
#endif
#define OTA_SOFTAP_IP               "192.168.4.1"
#define OTA_PIN_LEN                 6
#define OTA_WPA2_PASS_LEN           8
#define OTA_MAX_PIN_ATTEMPTS        5
#define OTA_INACTIVITY_TIMEOUT_MS   (5U * 60U * 1000U)
#define OTA_MIN_BATTERY_VOLTAGE_V   3.5f
#define OTA_REBOOT_DELAY_MS         2000U
#define OTA_IMG_HEADER_MIN_LEN      288U
#define OTA_LOG_RING_DEFAULT_SIZE   16384U

typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_READY,
    OTA_STATE_UPLOADING,
    OTA_STATE_SUCCESS,
    OTA_STATE_ERROR,
    OTA_STATE_LOCKED,
    OTA_STATE_EXPIRED,
    OTA_STATE_LOG_ACTIVE,
    OTA_STATE_SD_LOGS_ACTIVE
} ota_state_t;

typedef enum {
    OTA_IMG_OK = 0,
    OTA_IMG_ERR_TOO_SHORT,
    OTA_IMG_ERR_SIZE,
    OTA_IMG_ERR_MAGIC,
    OTA_IMG_ERR_CHIP,
    OTA_IMG_ERR_APP_DESC,
    OTA_IMG_ERR_PROJECT
} ota_image_check_result_t;

typedef struct {
    char ssid[33];
    char password[16];
    char pin[8];
    char ip[16];
} ota_session_creds_t;

typedef struct {
    ota_state_t state;
    ota_session_creds_t creds;
    uint32_t bytes_written;
    uint32_t total_bytes;
    uint8_t progress_pct;
    int pin_failures;
    uint32_t remaining_ms;
    bool log_client_seen;
    char message[64];
} ota_status_t;

typedef struct {
    uint32_t (*rng)(void);
    uint32_t (*now_ms)(void);
    bool (*start_http)(bool ota_enabled, bool log_enabled);
    void (*stop_http)(void);
    void (*restart_device)(void);
    bool (*ota_begin)(size_t size);
    bool (*ota_write)(const uint8_t *data, size_t len);
    bool (*ota_end)(void);
    void (*ota_abort)(void);
    bool (*ota_set_boot)(void);
} ota_service_ops_t;

typedef struct {
    uint8_t *buf;
    size_t capacity;
    uint64_t write_seq;
} ota_log_ring_t;

/* Funções puras e utilitárias (testáveis em host/Unity/PC Simulator) */
bool ota_service_generate_credentials(const uint8_t mac[6],
                                      uint32_t (*rng_fn)(void),
                                      ota_session_creds_t *out);
bool ota_service_generate_session_credentials(const uint8_t mac[6],
                                              const char *persistent_pass,
                                              uint32_t (*rng_fn)(void),
                                              ota_session_creds_t *out);
bool ota_service_rotate_softap_password(char *out_pass, size_t out_sz);
bool ota_service_pin_equals_const_time(const char *expected, const char *provided);
ota_image_check_result_t ota_service_validate_image_header(const uint8_t *buf,
                                                           size_t len,
                                                           size_t total_size,
                                                           size_t max_partition_size,
                                                           char *out_version,
                                                           size_t out_version_sz);
bool ota_service_check_battery_ok(float *out_voltage);
bool ota_service_is_session_expired(uint32_t now_ms,
                                    uint32_t last_activity_ms,
                                    uint32_t timeout_ms,
                                    ota_state_t state);

/* Ring buffer circular de logs */
bool ota_log_ring_init(ota_log_ring_t *r, size_t capacity);
void ota_log_ring_deinit(ota_log_ring_t *r);
void ota_log_ring_write(ota_log_ring_t *r, const uint8_t *data, size_t len);
size_t ota_log_ring_read(const ota_log_ring_t *r, uint64_t *cursor, uint8_t *out, size_t max_len);

/* Injeção de dependências para testes */
void ota_service_set_ops(const ota_service_ops_t *ops);

/* Ciclo de vida OTA, Logs Wi-Fi e Download de Logs SD sob demanda */
bool ota_service_start_ota(void);
void ota_service_stop_ota(void);
bool ota_service_start_log_session(void);
void ota_service_stop_log_session(void);
bool ota_service_start_sd_log_session(void);
void ota_service_stop_sd_log_session(void);

/* Boot one-shot pós-OTA */
bool ota_service_boot_prepare_log_capture(void);
bool ota_service_boot_start_pending_log_server(void);

/* Tick periódico (timeout de 5 min, reboot atrasado, encerramento assíncrono) */
void ota_service_tick(uint32_t now_ms);

/* Consulta de estado */
void ota_service_get_status(ota_status_t *out);
bool ota_service_is_busy(void);
bool ota_service_is_log_active(void);
bool ota_service_is_sd_log_session_active(void);

/* API de processamento de upload (usada pelo servidor HTTP e por testes) */
int ota_service_verify_pin_attempt(const char *provided_pin);
int ota_service_handle_upload_begin(const char *provided_pin,
                                    size_t content_length,
                                    size_t max_partition_size,
                                    bool keep_log_after_reboot);
int ota_service_handle_upload_chunk(const uint8_t *data, size_t len);
int ota_service_handle_upload_finish(void);
void ota_service_handle_upload_abort(const char *reason);

#ifdef __cplusplus
}
#endif

#endif /* OTA_SERVICE_H */
