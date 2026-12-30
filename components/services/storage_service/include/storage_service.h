#ifndef STORAGE_SERVICE_H
#define STORAGE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*is_mounted)(void);
    uint64_t (*get_size)(void);
    uint64_t (*get_free_bytes)(void);
    const char *(*get_mount_point)(void);
} storage_service_ops_t;

void storage_service_set_ops(const storage_service_ops_t *ops);

bool storage_service_sdcard_init(void);
bool storage_service_sdcard_format(void);
bool storage_service_sdcard_is_mounted(void);
uint64_t storage_service_sdcard_get_size(void);
uint64_t storage_service_sdcard_get_free_bytes(void);
const char *storage_service_sdcard_get_mount_point(void);

/* Mutex recursivo para serializar operacoes no microSD entre logger/upload/UI */
bool storage_service_sdcard_lock(uint32_t timeout_ms);
void storage_service_sdcard_unlock(void);

/* Restauracao offline do relogio: max(ultimo arquivo SD + 1s, NVS last_ts) */
#define STORAGE_SERVICE_MIN_VALID_EPOCH 1767225600U /* 2026-01-01 00:00:00 UTC */
bool storage_service_parse_log_filename_epoch(const char *filename, uint32_t *out_epoch);
uint32_t storage_service_select_restore_epoch(uint32_t sd_latest_epoch, uint32_t nvs_saved_epoch);
bool storage_service_restore_offline_clock(void);

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_SERVICE_H */
