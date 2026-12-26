#ifndef BLE_SCAN_SCREEN_H
#define BLE_SCAN_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ble_scan_screen_init(lv_obj_t *parent);
void ble_scan_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_SCAN_SCREEN_H */
