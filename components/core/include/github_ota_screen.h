#ifndef GITHUB_OTA_SCREEN_H
#define GITHUB_OTA_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_open_wifi_config)(void);
} github_ota_screen_callbacks_t;

void github_ota_screen_init(lv_obj_t *parent, const github_ota_screen_callbacks_t *cbs);
void github_ota_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* GITHUB_OTA_SCREEN_H */
