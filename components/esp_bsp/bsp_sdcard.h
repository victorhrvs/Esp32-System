#ifndef BSP_SDCARD_H
#define BSP_SDCARD_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t bsp_sdcard_init(void);
esp_err_t bsp_sdcard_format(void);
bool bsp_sdcard_is_mounted(void);
uint64_t bsp_sdcard_get_size(void);
uint64_t bsp_sdcard_get_free_bytes(void);
const char *bsp_sdcard_get_mount_point(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_SDCARD_H */
