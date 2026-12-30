#ifndef ROTATION_SCREEN_H
#define ROTATION_SCREEN_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t (*get_brightness)(void);
    void (*set_brightness)(uint8_t brightness, bool persist);
    bool (*has_sensor)(void);
    bool (*get_auto_rotation)(void);
    void (*set_auto_rotation)(bool enabled);
    uint16_t (*get_rotation)(void);
    uint16_t (*on_toggle_rotation)(void);
    void (*on_display_settings_changed)(void);
    void (*on_open_themes)(void);
} rotation_screen_callbacks_t;

void rotation_screen_init(lv_obj_t *parent, const rotation_screen_callbacks_t *cbs);
void rotation_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* ROTATION_SCREEN_H */
