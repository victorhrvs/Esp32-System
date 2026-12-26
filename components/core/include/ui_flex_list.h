#ifndef UI_FLEX_LIST_H
#define UI_FLEX_LIST_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

lv_obj_t *ui_flex_list_create(lv_obj_t *parent);
lv_obj_t *ui_flex_list_add_button(lv_obj_t *list, const char *symbol_icon, const char *txt);
bool ui_flex_list_is_item(lv_obj_t *obj);

#ifdef __cplusplus
}
#endif

#endif /* UI_FLEX_LIST_H */
