#ifndef SYSTEM_INFO_SCREEN_H
#define SYSTEM_INFO_SCREEN_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "phone_sync.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *active_app_name;
    bool has_app_settings;
    bool has_active_app;
    uint8_t initial_brightness;
    uint8_t (*get_brightness)(void);
    void (*on_brightness_changed)(uint8_t brightness, bool persist);
    void (*on_open_settings)(void);
    void (*on_open_app_settings)(void);
    void (*on_exit_app)(void);
} system_info_callbacks_t;

void system_info_screen_init(lv_obj_t *parent, const system_info_callbacks_t *cbs);
void system_info_screen_deinit(void);
void system_info_screen_refresh_now(void);
phone_gps_status_t system_info_screen_get_rendered_gps_state(void);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_INFO_SCREEN_H */
