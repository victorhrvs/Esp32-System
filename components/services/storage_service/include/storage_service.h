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

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_SERVICE_H */
