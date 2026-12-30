#ifndef THEME_SCREEN_H
#define THEME_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_theme_changed)(void);
} theme_screen_callbacks_t;

void theme_screen_init(lv_obj_t *parent, const theme_screen_callbacks_t *cbs);
void theme_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* THEME_SCREEN_H */
