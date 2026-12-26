#ifndef PC_MEM_TRACKER_H
#define PC_MEM_TRACKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PC_MEM_INTERNAL_TOTAL_BYTES   (320U * 1024U)
#define PC_MEM_PSRAM_TOTAL_BYTES      (8U * 1024U * 1024U)
#define PC_MEM_SPIRAM_THRESHOLD_BYTES 16384U
#define PC_MEM_BLE_RESERVE_BYTES      (48U * 1024U)
#define PC_MEM_WIFI_RESERVE_BYTES     (64U * 1024U)

typedef struct {
    size_t internal_used_bytes;
    size_t internal_peak_bytes;
    size_t psram_used_bytes;
    size_t psram_peak_bytes;
    size_t radio_reserve_bytes;
    size_t internal_free_bytes;
    size_t internal_total_bytes;
    size_t psram_free_bytes;
    size_t psram_total_bytes;
    size_t active_allocs;
    size_t internal_allocs;
    size_t psram_allocs;
} pc_mem_stats_t;

void *pc_mem_malloc(size_t size);
void *pc_mem_calloc(size_t nmemb, size_t size);
void *pc_mem_realloc(void *ptr, size_t new_size);
void pc_mem_free(void *ptr);

void pc_mem_get_stats(pc_mem_stats_t *out, bool ble_active, bool wifi_active);
void pc_mem_log_snapshot(const char *tag, bool ble_active, bool wifi_active);

#ifdef __cplusplus
}
#endif

#endif /* PC_MEM_TRACKER_H */
