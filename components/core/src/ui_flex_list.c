#include "ui_flex_list.h"

#include <stdbool.h>
#include <stddef.h>

#ifndef HOST_TESTING

lv_obj_t *ui_flex_list_create(lv_obj_t *parent)
{
    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 4, 0);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    return list;
}

lv_obj_t *ui_flex_list_add_button(lv_obj_t *list, const char *symbol_icon, const char *txt)
{
    static lv_style_t s_style_btn_base;
    static bool s_style_inited = false;
    if (!s_style_inited) {
        lv_style_init(&s_style_btn_base);
        lv_style_set_shadow_width(&s_style_btn_base, 0);
        lv_style_set_pad_ver(&s_style_btn_base, 6);
        lv_style_set_pad_hor(&s_style_btn_base, 8);
        lv_style_set_pad_column(&s_style_btn_base, 8);
        lv_style_set_bg_color(&s_style_btn_base, lv_color_make(35, 35, 48));
        lv_style_set_border_color(&s_style_btn_base, lv_color_make(60, 60, 80));
        lv_style_set_border_width(&s_style_btn_base, 1);
        lv_style_set_radius(&s_style_btn_base, 6);
        lv_style_set_text_color(&s_style_btn_base, lv_color_make(240, 240, 240));
        lv_style_set_text_font(&s_style_btn_base, &lv_font_montserrat_12);
        s_style_inited = true;
    }

    lv_obj_t *btn = lv_button_create(list);
    lv_obj_set_size(btn, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_style(btn, &s_style_btn_base, 0);
    lv_obj_set_user_flag(btn, 0U, true);

    if (symbol_icon != NULL && symbol_icon[0] != '\0') {
        lv_obj_t *icon_lbl = lv_label_create(btn);
        lv_label_set_text(icon_lbl, symbol_icon);
        lv_obj_set_style_text_font(icon_lbl, &lv_font_montserrat_12, 0);
    }

    if (txt != NULL) {
        lv_obj_t *label = lv_label_create(btn);
        lv_label_set_text(label, txt);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
        lv_obj_set_flex_grow(label, 1);
    }

    return btn;
}

bool ui_flex_list_is_item(lv_obj_t *obj)
{
    return (obj != NULL) && lv_obj_get_user_flag(obj, 0U);
}

#else
lv_obj_t *ui_flex_list_create(lv_obj_t *parent) { (void)parent; return NULL; }
lv_obj_t *ui_flex_list_add_button(lv_obj_t *list, const char *symbol_icon, const char *txt)
{
    (void)list; (void)symbol_icon; (void)txt; return NULL;
}
bool ui_flex_list_is_item(lv_obj_t *obj) { (void)obj; return false; }
#endif
