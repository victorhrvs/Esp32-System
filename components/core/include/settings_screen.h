#ifndef SETTINGS_SCREEN_H
#define SETTINGS_SCREEN_H

#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t (*get_rotation)(void);
    uint16_t (*on_toggle_rotation)(void);
    void (*on_open_wifi_config)(void);
    void (*on_open_ble_scan)(void);
    void (*on_open_ota)(void);
    void (*on_open_wifi_logs)(void);
} settings_screen_callbacks_t;

void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs);
void settings_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_SCREEN_H */
