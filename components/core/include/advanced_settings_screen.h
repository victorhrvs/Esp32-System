#ifndef ADVANCED_SETTINGS_SCREEN_H
#define ADVANCED_SETTINGS_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_open_ota)(void);
    void (*on_open_github_ota)(void);
    void (*on_open_wifi_logs)(void);
    void (*on_open_sd_logs)(void);
} advanced_settings_callbacks_t;

void advanced_settings_screen_init(lv_obj_t *parent, const advanced_settings_callbacks_t *cbs);
void advanced_settings_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* ADVANCED_SETTINGS_SCREEN_H */
