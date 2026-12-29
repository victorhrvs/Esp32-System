#ifndef LAUNCHER_SCREEN_H
#define LAUNCHER_SCREEN_H

#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LAUNCHER_CARDS_PER_PAGE 3

typedef void (*launcher_open_app_cb_t)(const char *app_id);
typedef void (*launcher_open_settings_cb_t)(void);

int launcher_screen_get_cards_per_page(void);
int launcher_screen_get_page_count(void);
void launcher_screen_create_page(lv_obj_t *parent,
                                 int page_index,
                                 int total_pages,
                                 launcher_open_app_cb_t on_open_app,
                                 launcher_open_settings_cb_t on_open_settings);
void launcher_screen_refresh_status(void);
void launcher_screen_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* LAUNCHER_SCREEN_H */
