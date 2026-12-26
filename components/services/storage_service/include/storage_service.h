#ifndef STORAGE_SERVICE_H
#define STORAGE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool storage_service_sdcard_init(void);
bool storage_service_sdcard_format(void);
bool storage_service_sdcard_is_mounted(void);
uint64_t storage_service_sdcard_get_size(void);
uint64_t storage_service_sdcard_get_free_bytes(void);
const char *storage_service_sdcard_get_mount_point(void);

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_SERVICE_H */
