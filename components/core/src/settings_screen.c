#include "settings_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"

#ifndef HOST_TESTING

static settings_screen_callbacks_t s_cbs = {0};

static void wifi_cfg_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_wifi_config != NULL) {
        s_cbs.on_open_wifi_config();
    }
}

static void bt_cfg_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_bt_config != NULL) {
        s_cbs.on_open_bt_config();
    }
}

static void rotation_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_rotation != NULL) {
        s_cbs.on_open_rotation();
    }
}

static void advanced_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_advanced != NULL) {
        s_cbs.on_open_advanced();
    }
}

static void style_settings_btn(lv_obj_t *btn, bool narrow)
{
    if (narrow) {
        lv_obj_set_style_pad_hor(btn, 6, 0);
        lv_obj_set_style_text_font(btn, &ui_font_10, 0);
    }
}

void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    settings_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (settings_screen_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    bool narrow = (dw < 240);

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 10);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    lv_obj_t *btn_wifi = ui_flex_list_add_button(list, LV_SYMBOL_WIFI,
                                                 narrow ? "Config. Wi-Fi" : "Configurar Wi-Fi");
    style_settings_btn(btn_wifi, narrow);
    lv_obj_add_event_cb(btn_wifi, wifi_cfg_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_bt = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH, "Config. Bluetooth");
    style_settings_btn(btn_bt, narrow);
    lv_obj_add_event_cb(btn_bt, bt_cfg_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_rot = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH, "Tela e Rotação");
    style_settings_btn(btn_rot, narrow);
    lv_obj_add_event_cb(btn_rot, rotation_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_adv = ui_flex_list_add_button(list, LV_SYMBOL_SETTINGS, "Config. Avançadas");
    style_settings_btn(btn_adv, narrow);
    lv_obj_add_event_cb(btn_adv, advanced_btn_cb, LV_EVENT_CLICKED, NULL);
}

void settings_screen_deinit(void)
{
    s_cbs = (settings_screen_callbacks_t){0};
}

#else
void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void settings_screen_deinit(void) {}
#endif
