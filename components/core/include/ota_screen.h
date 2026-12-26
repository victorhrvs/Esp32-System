#ifndef OTA_SCREEN_H
#define OTA_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ota_screen_init(lv_obj_t *parent);
void ota_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* OTA_SCREEN_H */
