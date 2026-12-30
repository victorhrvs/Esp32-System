#include "rotation_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "system_config_storage.h"
#include "screen_power.h"

#include <stdio.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static const char *TAG = "rotation_screen";
#endif

#ifndef HOST_TESTING

static const uint16_t k_timeout_options_s[] = { 15U, 30U, 60U, 120U, 300U, 0U };
#define TIMEOUT_OPTIONS_COUNT ((int)(sizeof(k_timeout_options_s) / sizeof(k_timeout_options_s[0])))

static rotation_screen_callbacks_t s_cbs = {0};
static lv_obj_t *s_bright_val_lbl = NULL;
static lv_obj_t *s_timeout_val_lbl = NULL;
static lv_obj_t *s_sleep_val_lbl = NULL;
static lv_obj_t *s_auto_sw = NULL;
static lv_obj_t *s_rot_val_lbl = NULL;
static lv_obj_t *s_c6_note_lbl = NULL;
static bool s_narrow = false;

static void notify_display_changed(void)
{
    if (s_cbs.on_display_settings_changed != NULL) {
        s_cbs.on_display_settings_changed();
    }
}

static const char *format_timeout_label(uint16_t seconds)
{
    switch (seconds) {
        case 15U:  return "15s";
        case 30U:  return "30s";
        case 60U:  return "1m";
        case 120U: return "2m";
        case 300U: return "5m";
        case 0U:   return "Nunca";
        default:   return "30s";
    }
}

static const char *format_sleep_label(uint8_t mode, bool narrow)
{
    if (mode == SCREEN_SLEEP_LIGHT) {
        return narrow ? "Light" : "Light Sleep";
    }
    if (mode == SCREEN_SLEEP_DEEP) {
        return narrow ? "Deep" : "Deep Sleep";
    }
    return narrow ? "Tela" : "Apenas tela";
}

static void update_rotation_label(void)
{
    if (s_rot_val_lbl == NULL) {
        return;
    }
    uint16_t rot = (s_cbs.get_rotation != NULL) ? s_cbs.get_rotation() : 90U;
    char buf[16];
    snprintf(buf, sizeof(buf), "%u°", (unsigned)rot);
    lv_label_set_text(s_rot_val_lbl, buf);
}

static void update_timeout_label(uint16_t seconds)
{
    if (s_timeout_val_lbl != NULL) {
        lv_label_set_text(s_timeout_val_lbl, format_timeout_label(seconds));
    }
}

static void update_sleep_label(uint8_t mode)
{
    if (s_sleep_val_lbl != NULL) {
        lv_label_set_text(s_sleep_val_lbl, format_sleep_label(mode, s_narrow));
    }
    if (s_c6_note_lbl != NULL) {
        lv_obj_set_hidden(s_c6_note_lbl, mode != SCREEN_SLEEP_DEEP);
    }
}

static void sync_auto_switch(void)
{
    if (s_auto_sw == NULL) {
        return;
    }
    bool en = (s_cbs.get_auto_rotation != NULL) ? s_cbs.get_auto_rotation() : false;
    if (en) {
        lv_obj_add_state(s_auto_sw, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(s_auto_sw, LV_STATE_CHECKED);
    }
}

static void brightness_slider_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) {
        return;
    }
    lv_obj_t *slider = lv_event_get_target_obj(e);
    int v = lv_slider_get_value(slider);
    if (v < 1) v = 1;
    if (v > 100) v = 100;

    if (s_bright_val_lbl != NULL) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%d%%", v);
        lv_label_set_text(s_bright_val_lbl, buf);
    }
    if (s_cbs.set_brightness != NULL) {
        s_cbs.set_brightness((uint8_t)v, (code == LV_EVENT_RELEASED));
    }
    lv_event_stop_bubbling(e);
}

static void timeout_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    uint16_t cur = system_config_load_screen_timeout_s(30U);
    int idx = 0;
    for (int i = 0; i < TIMEOUT_OPTIONS_COUNT; i++) {
        if (k_timeout_options_s[i] == cur) {
            idx = i;
            break;
        }
    }
    uint16_t next = k_timeout_options_s[(idx + 1) % TIMEOUT_OPTIONS_COUNT];
    (void)system_config_save_screen_timeout_s(next);
    update_timeout_label(next);
    notify_display_changed();
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    ESP_LOGI(TAG, "Screen timeout -> %u s", (unsigned)next);
#endif
}

static void pre_dim_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool en = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    (void)system_config_save_pre_dim(en);
    notify_display_changed();
}

static void sleep_mode_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    uint8_t cur = system_config_load_sleep_mode(SCREEN_SLEEP_NONE);
    uint8_t next = (uint8_t)((cur + 1U) % 3U);
    (void)system_config_save_sleep_mode(next);
    update_sleep_label(next);
    notify_display_changed();
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    ESP_LOGI(TAG, "Sleep mode -> %u", (unsigned)next);
#endif
}

static void auto_rot_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    lv_obj_t *sw = lv_event_get_target_obj(e);
    bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (s_cbs.set_auto_rotation != NULL) {
        s_cbs.set_auto_rotation(en);
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    ESP_LOGI(TAG, "Auto-rotation -> %s", en ? "ON" : "OFF");
#endif
}

static void rot_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_cbs.on_toggle_rotation != NULL) {
        uint16_t next = s_cbs.on_toggle_rotation();
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
        ESP_LOGI(TAG, "Display rotated manually to %u deg", (unsigned)next);
#else
        (void)next;
#endif
    }
    sync_auto_switch();
    update_rotation_label();
}

static void bat_pct_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool en = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    (void)system_config_save_status_bat_pct(en);
    notify_display_changed();
}

static void theme_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_cbs.on_open_themes != NULL) {
        s_cbs.on_open_themes();
    }
}

static void hide_inactive_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool en = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    (void)system_config_save_status_hide_inactive(en);
    notify_display_changed();
}

void rotation_screen_init(lv_obj_t *parent, const rotation_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    rotation_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (rotation_screen_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    bool narrow = (dw < 240);
    s_narrow = narrow;
    bool has_sensor = (s_cbs.has_sensor != NULL) ? s_cbs.has_sensor() : false;

    const ui_theme_t *th = ui_theme_get_active();
    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 10);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_hex(th->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(th->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_pad_row(list, 4, 0);

    /* 1. Brilho (slider 1..100%) */
    uint8_t init_b = (s_cbs.get_brightness != NULL) ? s_cbs.get_brightness() : system_config_load_brightness(60U);
    if (init_b < 1U) init_b = 1U;
    if (init_b > 100U) init_b = 100U;

    lv_obj_t *bright_row = lv_obj_create(list);
    lv_obj_set_size(bright_row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(bright_row, lv_color_hex(th->item_bg), 0);
    lv_obj_set_style_border_color(bright_row, lv_color_hex(th->item_border), 0);
    lv_obj_set_style_border_width(bright_row, 1, 0);
    lv_obj_set_style_radius(bright_row, 6, 0);
    lv_obj_set_style_pad_hor(bright_row, narrow ? 6 : 8, 0);
    lv_obj_set_style_pad_ver(bright_row, 6, 0);
    lv_obj_set_style_pad_row(bright_row, 6, 0);
    lv_obj_set_flex_flow(bright_row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(bright_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(bright_row, false);
    lv_obj_set_clickable(bright_row, false);

    lv_obj_t *bright_hdr = lv_obj_create(bright_row);
    lv_obj_set_size(bright_hdr, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bright_hdr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bright_hdr, 0, 0);
    lv_obj_set_style_pad_all(bright_hdr, 0, 0);
    lv_obj_set_flex_flow(bright_hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bright_hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bright_hdr, false);
    lv_obj_set_clickable(bright_hdr, false);

    lv_obj_t *bright_lbl = lv_label_create(bright_hdr);
    lv_label_set_text(bright_lbl, "Brilho");
    lv_obj_set_style_text_font(bright_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(bright_lbl, lv_color_hex(th->text_primary), 0);

    s_bright_val_lbl = lv_label_create(bright_hdr);
    char bbuf[12];
    snprintf(bbuf, sizeof(bbuf), "%u%%", (unsigned)init_b);
    lv_label_set_text(s_bright_val_lbl, bbuf);
    lv_obj_set_style_text_font(s_bright_val_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_bright_val_lbl, lv_color_hex(th->accent_text), 0);

    lv_obj_t *slider = lv_slider_create(bright_row);
    lv_slider_set_range(slider, 1, 100);
    lv_slider_set_value(slider, init_b, LV_ANIM_OFF);
    lv_obj_set_size(slider, lv_pct(100), 8);
    lv_obj_set_style_bg_color(slider, lv_color_hex(th->dot_inactive), LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(th->accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(th->icon_color), LV_PART_KNOB);
    lv_obj_set_ext_click_area(slider, 8);
    lv_obj_add_event_cb(slider, brightness_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, brightness_slider_cb, LV_EVENT_RELEASED, NULL);

    /* 2. Tema (abre sub-tela dedicada Temas) */
    lv_obj_t *btn_theme = ui_flex_list_add_button(list, LV_SYMBOL_TINT, "Tema");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_theme, 6, 0);
        lv_obj_set_style_text_font(btn_theme, &ui_font_10, 0);
    }
    lv_obj_set_flex_align(btn_theme, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *theme_val = lv_label_create(btn_theme);
    lv_label_set_text(theme_val, th->name);
    lv_obj_set_style_text_font(theme_val, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(theme_val, lv_color_hex(th->accent_text), 0);
    lv_obj_add_event_cb(btn_theme, theme_btn_cb, LV_EVENT_CLICKED, NULL);

    /* 3. Tempo de tela */
    uint16_t tout_s = system_config_load_screen_timeout_s(30U);
    lv_obj_t *btn_tout = ui_flex_list_add_button(list, LV_SYMBOL_EYE_OPEN,
                                                 narrow ? "Apagar tela" : "Tempo de tela");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_tout, 6, 0);
        lv_obj_set_style_text_font(btn_tout, &ui_font_10, 0);
    }
    lv_obj_set_flex_align(btn_tout, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_timeout_val_lbl = lv_label_create(btn_tout);
    lv_obj_set_style_text_font(s_timeout_val_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_timeout_val_lbl, lv_color_hex(th->accent_text), 0);
    update_timeout_label(tout_s);
    lv_obj_add_event_cb(btn_tout, timeout_btn_cb, LV_EVENT_CLICKED, NULL);

    /* 3. Pré-escurecer */
    (void)ui_flex_list_add_switch(list,
                                  "Pré-escurecer",
                                  system_config_load_pre_dim(true),
                                  pre_dim_sw_cb,
                                  NULL);

    /* 4. Modo de sono (Sleep) */
    uint8_t sleep_md = system_config_load_sleep_mode(SCREEN_SLEEP_NONE);
    lv_obj_t *btn_sleep = ui_flex_list_add_button(list, LV_SYMBOL_POWER,
                                                  narrow ? "Sleep" : "Modo de sono");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_sleep, 6, 0);
        lv_obj_set_style_text_font(btn_sleep, &ui_font_10, 0);
    }
    lv_obj_set_flex_align(btn_sleep, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_sleep_val_lbl = lv_label_create(btn_sleep);
    lv_obj_set_style_text_font(s_sleep_val_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_sleep_val_lbl, lv_color_hex(th->accent_text), 0);
    update_sleep_label(sleep_md);
    lv_obj_add_event_cb(btn_sleep, sleep_mode_btn_cb, LV_EVENT_CLICKED, NULL);

#if defined(CONFIG_IDF_TARGET_ESP32C6)
    s_c6_note_lbl = lv_label_create(list);
    lv_label_set_text(s_c6_note_lbl, "No C6, Deep Sleep acorda pelo botão RESET");
    lv_obj_set_width(s_c6_note_lbl, lv_pct(100));
    lv_label_set_long_mode(s_c6_note_lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_c6_note_lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_c6_note_lbl, lv_color_make(255, 185, 70), 0);
    lv_obj_set_style_pad_hor(s_c6_note_lbl, 4, 0);
    lv_obj_set_hidden(s_c6_note_lbl, sleep_md != SCREEN_SLEEP_DEEP);
#endif

    /* 5. Rotação automática (apenas se possuir sensor IMU) */
    if (has_sensor) {
        s_auto_sw = ui_flex_list_add_switch(list,
                                            narrow ? "Auto-rotação" : "Rotação automática",
                                            (s_cbs.get_auto_rotation != NULL) ? s_cbs.get_auto_rotation() : false,
                                            auto_rot_sw_cb,
                                            NULL);
    }

    /* 6. Rotacionar tela (manual 0/90/180/270) */
    lv_obj_t *btn_rot = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH,
                                                narrow ? "Rotacionar" : "Rotacionar Tela");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_rot, 6, 0);
        lv_obj_set_style_text_font(btn_rot, &ui_font_10, 0);
    }
    lv_obj_set_flex_align(btn_rot, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_rot_val_lbl = lv_label_create(btn_rot);
    lv_obj_set_style_text_font(s_rot_val_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_rot_val_lbl, lv_color_hex(th->accent_text), 0);
    update_rotation_label();
    lv_obj_add_event_cb(btn_rot, rot_btn_cb, LV_EVENT_CLICKED, NULL);

    /* 7. Mostrar % bateria na status bar */
    (void)ui_flex_list_add_switch(list,
                                  narrow ? "% bateria" : "Mostrar % bateria",
                                  system_config_load_status_bat_pct(true),
                                  bat_pct_sw_cb,
                                  NULL);

    /* 8. Ocultar ícones inativos na status bar */
    (void)ui_flex_list_add_switch(list,
                                  narrow ? "Ocultar inativos" : "Ocultar ícones inativos",
                                  system_config_load_status_hide_inactive(false),
                                  hide_inactive_sw_cb,
                                  NULL);
}

void rotation_screen_deinit(void)
{
    s_bright_val_lbl = NULL;
    s_timeout_val_lbl = NULL;
    s_sleep_val_lbl = NULL;
    s_auto_sw = NULL;
    s_rot_val_lbl = NULL;
    s_c6_note_lbl = NULL;
    s_cbs = (rotation_screen_callbacks_t){0};
}

#else
void rotation_screen_init(lv_obj_t *parent, const rotation_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void rotation_screen_deinit(void) {}
#endif
