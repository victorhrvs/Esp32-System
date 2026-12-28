#ifndef BT_CONFIG_SCREEN_H
#define BT_CONFIG_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_open_ble_scan)(void);
} bt_config_screen_callbacks_t;

void bt_config_screen_init(lv_obj_t *parent, const bt_config_screen_callbacks_t *cbs);
void bt_config_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* BT_CONFIG_SCREEN_H */
