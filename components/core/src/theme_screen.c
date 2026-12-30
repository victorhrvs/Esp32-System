#include "theme_screen.h"
#include "shell_ui.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"

#include <stdint.h>

#ifndef HOST_TESTING

static theme_screen_callbacks_t s_cbs = {0};

static void theme_item_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    uint8_t id = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (id == ui_theme_get_active_id()) {
        return;
    }
    if (ui_theme_set_active(id, true) && s_cbs.on_theme_changed != NULL) {
        s_cbs.on_theme_changed();
    }
}

void theme_screen_init(lv_obj_t *parent, const theme_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    theme_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (theme_screen_callbacks_t){0};
    }

    const ui_theme_t *th = ui_theme_get_active();
    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    bool narrow = (dw < 240);

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 10);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_hex(th->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(th->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_pad_row(list, 4, 0);

    uint8_t active_id = ui_theme_get_active_id();
    uint8_t count = ui_theme_get_count();
    for (uint8_t i = 0; i < count; i++) {
        const ui_theme_t *item = ui_theme_get_by_id(i);
        if (item == NULL) {
            continue;
        }
        bool is_active = (item->id == active_id);
        lv_obj_t *btn = ui_flex_list_add_button(list,
                                                is_active ? LV_SYMBOL_OK : LV_SYMBOL_TINT,
                                                item->name);
        if (narrow) {
            lv_obj_set_style_pad_hor(btn, 6, 0);
            lv_obj_set_style_text_font(btn, &ui_font_10, 0);
        }
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *icon = lv_obj_get_child(btn, 0);
        if (icon != NULL) {
            lv_obj_set_style_text_color(icon, lv_color_hex(is_active ? th->accent_text : th->text_muted), 0);
        }
        if (is_active) {
            lv_obj_set_style_border_color(btn, lv_color_hex(th->accent), 0);
        }

        if (!narrow && item->subtitle != NULL && item->subtitle[0] != '\0') {
            lv_obj_t *sub = lv_label_create(btn);
            lv_label_set_text(sub, item->subtitle);
            lv_obj_set_style_text_font(sub, &ui_font_10, 0);
            lv_obj_set_style_text_color(sub, lv_color_hex(is_active ? th->accent_text : th->text_secondary), 0);
        }

        lv_obj_add_event_cb(btn, theme_item_click_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)item->id);
    }
}

void theme_screen_deinit(void)
{
    s_cbs = (theme_screen_callbacks_t){0};
}

#else
void theme_screen_init(lv_obj_t *parent, const theme_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void theme_screen_deinit(void) {}
#endif
