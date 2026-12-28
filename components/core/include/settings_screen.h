#ifndef SETTINGS_SCREEN_H
#define SETTINGS_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_open_wifi_config)(void);
    void (*on_open_bt_config)(void);
    void (*on_open_rotation)(void);
    void (*on_open_advanced)(void);
} settings_screen_callbacks_t;

void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs);
void settings_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_SCREEN_H */
