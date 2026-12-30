#include "ui_flex_list.h"
#include "ui_fonts.h"
#include "ui_theme.h"

#include <stdbool.h>
#include <stddef.h>

#ifndef HOST_TESTING

static lv_style_t s_style_btn_base;
static lv_style_t s_style_btn_pressed;
static bool s_style_inited = false;

static void ensure_flex_list_styles(void)
{
    const ui_theme_t *th = ui_theme_get_active();
    if (!s_style_inited) {
        lv_style_init(&s_style_btn_base);
        lv_style_set_shadow_width(&s_style_btn_base, 0);
        lv_style_set_pad_ver(&s_style_btn_base, 6);
        lv_style_set_pad_hor(&s_style_btn_base, 8);
        lv_style_set_pad_column(&s_style_btn_base, 8);
        lv_style_set_border_width(&s_style_btn_base, 1);
        lv_style_set_radius(&s_style_btn_base, 6);
        lv_style_set_text_font(&s_style_btn_base, &ui_font_12);

        lv_style_init(&s_style_btn_pressed);
        s_style_inited = true;
    }
    lv_style_set_bg_color(&s_style_btn_base, lv_color_hex(th->item_bg));
    lv_style_set_border_color(&s_style_btn_base, lv_color_hex(th->item_border));
    lv_style_set_text_color(&s_style_btn_base, lv_color_hex(th->text_primary));
    lv_style_set_bg_color(&s_style_btn_pressed, lv_color_hex(th->item_pressed));
    lv_style_set_border_color(&s_style_btn_pressed, lv_color_hex(th->accent));
}

void ui_flex_list_refresh_theme(void)
{
    if (!s_style_inited) {
        return;
    }
    ensure_flex_list_styles();
    lv_obj_report_style_change(&s_style_btn_base);
    lv_obj_report_style_change(&s_style_btn_pressed);
}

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
    ensure_flex_list_styles();

    lv_obj_t *btn = lv_button_create(list);
    lv_obj_set_size(btn, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_style(btn, &s_style_btn_base, 0);
    lv_obj_add_style(btn, &s_style_btn_pressed, LV_STATE_PRESSED);
    lv_obj_set_user_flag(btn, 0U, true);

    if (symbol_icon != NULL && symbol_icon[0] != '\0') {
        lv_obj_t *icon_lbl = lv_label_create(btn);
        lv_label_set_text(icon_lbl, symbol_icon);
        lv_obj_set_style_text_font(icon_lbl, &ui_font_12, 0);
    }

    if (txt != NULL) {
        lv_obj_t *label = lv_label_create(btn);
        lv_label_set_text(label, txt);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
        lv_obj_set_flex_grow(label, 1);
    }

    return btn;
}

static void switch_row_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_user_data(e);
    if (sw == NULL) {
        return;
    }
    if (lv_obj_has_state(sw, LV_STATE_CHECKED)) {
        lv_obj_remove_state(sw, LV_STATE_CHECKED);
    } else {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    (void)lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, NULL);
}

void ui_flex_list_bind_switch_row(lv_obj_t *row, lv_obj_t *sw)
{
    if (row == NULL || sw == NULL) {
        return;
    }
    lv_obj_set_clickable(row, true);
    lv_obj_set_clickable(sw, false);
    lv_obj_add_event_cb(row, switch_row_click_cb, LV_EVENT_CLICKED, sw);
}

lv_obj_t *ui_flex_list_add_switch(lv_obj_t *list,
                                  const char *txt,
                                  bool checked,
                                  lv_event_cb_t on_change_cb,
                                  void *user_data)
{
    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    bool narrow = (dw > 0 && dw < 240);

    const ui_theme_t *th = ui_theme_get_active();
    lv_obj_t *row = lv_button_create(list);
    lv_obj_set_size(row, LV_PCT(100), narrow ? 30 : 34);
    lv_obj_set_style_bg_color(row, lv_color_hex(th->item_bg), 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(th->item_pressed), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(row, lv_color_hex(th->item_border), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 6, 0);
    lv_obj_set_style_shadow_width(row, 0, 0);
    lv_obj_set_style_pad_hor(row, narrow ? 6 : 8, 0);
    lv_obj_set_style_pad_ver(row, 2, 0);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_user_flag(row, 0U, true);

    lv_obj_t *lbl = lv_label_create(row);
    lv_label_set_text(lbl, txt != NULL ? txt : "");
    lv_obj_set_flex_grow(lbl, 1);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(th->text_primary), 0);

    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, narrow ? 34 : 38, narrow ? 18 : 20);
    lv_obj_set_style_bg_color(sw, lv_color_hex(th->dot_inactive), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sw, lv_color_hex(th->accent), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (checked) {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    if (on_change_cb != NULL) {
        lv_obj_add_event_cb(sw, on_change_cb, LV_EVENT_VALUE_CHANGED, user_data);
    }
    ui_flex_list_bind_switch_row(row, sw);
    return sw;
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
lv_obj_t *ui_flex_list_add_switch(lv_obj_t *list,
                                  const char *txt,
                                  bool checked,
                                  lv_event_cb_t on_change_cb,
                                  void *user_data)
{
    (void)list; (void)txt; (void)checked; (void)on_change_cb; (void)user_data;
    return NULL;
}
void ui_flex_list_bind_switch_row(lv_obj_t *row, lv_obj_t *sw) { (void)row; (void)sw; }
bool ui_flex_list_is_item(lv_obj_t *obj) { (void)obj; return false; }
void ui_flex_list_refresh_theme(void) {}
#endif
