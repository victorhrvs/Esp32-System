#ifndef SD_LOG_SCREEN_H
#define SD_LOG_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void sd_log_screen_init(lv_obj_t *parent);
void sd_log_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* SD_LOG_SCREEN_H */
