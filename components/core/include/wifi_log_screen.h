#ifndef WIFI_LOG_SCREEN_H
#define WIFI_LOG_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void wifi_log_screen_init(lv_obj_t *parent);
void wifi_log_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_LOG_SCREEN_H */
