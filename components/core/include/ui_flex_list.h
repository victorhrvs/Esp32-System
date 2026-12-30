#ifndef UI_FLEX_LIST_H
#define UI_FLEX_LIST_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

lv_obj_t *ui_flex_list_create(lv_obj_t *parent);
lv_obj_t *ui_flex_list_add_button(lv_obj_t *list, const char *symbol_icon, const char *txt);
lv_obj_t *ui_flex_list_add_switch(lv_obj_t *list,
                                  const char *txt,
                                  bool checked,
                                  lv_event_cb_t on_change_cb,
                                  void *user_data);
void ui_flex_list_bind_switch_row(lv_obj_t *row, lv_obj_t *sw);
bool ui_flex_list_is_item(lv_obj_t *obj);
void ui_flex_list_refresh_theme(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_FLEX_LIST_H */
