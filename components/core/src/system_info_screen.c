#include "system_info_screen.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "ui_status_bar.h"
#include "system_hal.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_TESTING

static system_info_callbacks_t s_cbs = {0};
static lv_timer_t *s_timer = NULL;
static ui_status_bar_t s_status_bar;

static lv_obj_t *s_lbl_time = NULL;
static lv_obj_t *s_lbl_chip = NULL;
static lv_obj_t *s_lbl_temp = NULL;
static lv_obj_t *s_lbl_freq = NULL;
static lv_obj_t *s_lbl_bright = NULL;
static lv_obj_t *s_slider_bright = NULL;
static lv_obj_t *s_lbl_ram = NULL;
static lv_obj_t *s_lbl_psram = NULL;
static lv_obj_t *s_lbl_flash = NULL;
static lv_obj_t *s_lbl_sd = NULL;
static lv_obj_t *s_lbl_bat = NULL;
static lv_obj_t *s_lbl_reset = NULL;

static void set_label_if_changed(lv_obj_t *lbl, const char *text)
{
    if (lbl == NULL || text == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(lbl);
    if (cur == NULL || strcmp(cur, text) != 0) {
        lv_label_set_text(lbl, text);
    }
}

static void refresh_cb(lv_timer_t *t)
{
    (void)t;
    char buf[48];

    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (lt != NULL) {
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", lt->tm_hour, lt->tm_min, lt->tm_sec);
        set_label_if_changed(s_lbl_time, buf);
    }

    if (s_cbs.get_brightness != NULL) {
        uint8_t b = s_cbs.get_brightness();
        if (b < 1U) b = 1U;
        if (b > 100U) b = 100U;
        snprintf(buf, sizeof(buf), "%u%%", (unsigned)b);
        set_label_if_changed(s_lbl_bright, buf);
        if (s_slider_bright != NULL && lv_slider_get_value(s_slider_bright) != (int32_t)b) {
            lv_slider_set_value(s_slider_bright, (int32_t)b, LV_ANIM_OFF);
        }
    }

    system_hal_info_t info;
    if (!system_hal_get_info(&info)) {
        ui_status_bar_update(&s_status_bar, NULL);
        return;
    }

    ui_status_bar_update(&s_status_bar, &info);

    set_label_if_changed(s_lbl_chip, info.chip_name);

    snprintf(buf, sizeof(buf), "%u MHz", (unsigned)info.cpu_freq_mhz);
    set_label_if_changed(s_lbl_freq, buf);

    if (info.has_temp) {
        snprintf(buf, sizeof(buf), "%.1f °C", info.chip_temp_c);
        set_label_if_changed(s_lbl_temp, buf);
    } else {
        set_label_if_changed(s_lbl_temp, "--");
    }

    snprintf(buf, sizeof(buf), "%u / %u KB",
             (unsigned)(info.ram_free_bytes / 1024U),
             (unsigned)(info.ram_total_bytes / 1024U));
    set_label_if_changed(s_lbl_ram, buf);

    if (info.psram_total_bytes > 0) {
        snprintf(buf, sizeof(buf), "%.1f / %.1f MB",
                 (double)info.psram_free_bytes / (1024.0 * 1024.0),
                 (double)info.psram_total_bytes / (1024.0 * 1024.0));
        set_label_if_changed(s_lbl_psram, buf);
    } else {
        set_label_if_changed(s_lbl_psram, "N/A");
    }

    if (info.flash_total_bytes > 0) {
        snprintf(buf, sizeof(buf), "%.1f / %.1f MB",
                 (double)info.flash_free_bytes / (1024.0 * 1024.0),
                 (double)info.flash_total_bytes / (1024.0 * 1024.0));
        set_label_if_changed(s_lbl_flash, buf);
    } else {
        set_label_if_changed(s_lbl_flash, "--");
    }

    if (info.sd_mounted) {
        snprintf(buf, sizeof(buf), "%.1f / %.1f GB",
                 (double)info.sd_free_bytes / (1024.0 * 1024.0 * 1024.0),
                 (double)info.sd_total_bytes / (1024.0 * 1024.0 * 1024.0));
        set_label_if_changed(s_lbl_sd, buf);
    } else {
        set_label_if_changed(s_lbl_sd, "Sem SD");
    }

    if (info.has_battery) {
        snprintf(buf, sizeof(buf), "%.2f V%s",
                 info.battery_voltage_v,
                 info.battery_charging ? " (USB)" : "");
        set_label_if_changed(s_lbl_bat, buf);
    } else {
        set_label_if_changed(s_lbl_bat, "--");
    }

    set_label_if_changed(s_lbl_reset,
                         (info.reset_reason_str[0] != '\0') ? info.reset_reason_str : "--");
}

static lv_obj_t *add_info_row(lv_obj_t *list, const char *key, const char *val_init, bool narrow)
{
    lv_obj_t *row = ui_flex_list_add_button(list, NULL, key);
    lv_obj_set_clickable(row, false);
    lv_obj_set_style_pad_ver(row, narrow ? 3 : 4, 0);
    if (narrow) {
        lv_obj_set_style_pad_hor(row, 6, 0);
        lv_obj_set_style_text_font(row, &ui_font_10, 0);
    }

    lv_obj_t *val = lv_label_create(row);
    lv_label_set_text(val, val_init);
    lv_obj_set_style_text_font(val, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(val, lv_color_make(180, 190, 220), 0);
    return val;
}

static void slider_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) {
        return;
    }
    lv_obj_t *slider = lv_event_get_target_obj(e);
    int v = lv_slider_get_value(slider);
    if (v < 1) v = 1;
    if (v > 100) v = 100;

    char buf[16];
    snprintf(buf, sizeof(buf), "%d%%", v);
    set_label_if_changed(s_lbl_bright, buf);

    if (s_cbs.on_brightness_changed != NULL) {
        s_cbs.on_brightness_changed((uint8_t)v, (code == LV_EVENT_RELEASED));
    }
    lv_event_stop_bubbling(e);
}

static void open_settings_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_settings != NULL) {
        s_cbs.on_open_settings();
    }
}

static void open_app_settings_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_app_settings != NULL) {
        s_cbs.on_open_app_settings();
    }
}

static void exit_app_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_exit_app != NULL) {
        s_cbs.on_exit_app();
    }
}

void system_info_screen_init(lv_obj_t *parent, const system_info_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    system_info_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        memset(&s_cbs, 0, sizeof(s_cbs));
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    bool narrow = (dw < 240);

    lv_obj_set_style_bg_color(parent, lv_color_hex(ui_theme_get_active()->bg_overlay), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    ui_status_bar_create(&s_status_bar,
                         parent,
                         UI_STATUS_BAR_TITLE,
                         narrow ? "Sys Info" : "System Info");

    int32_t list_y = ui_status_bar_get_height(narrow) + 4;
    int32_t list_h = narrow ? (dh - list_y - 26) : (dh - list_y - 24);
    if (list_h < 60) list_h = 60;

    /* Lista rolável */
    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, list_h);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, list_y);
    lv_obj_set_style_bg_color(list, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(list, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    /* Botões de ação no topo da lista (sistema e apps) */
    if (s_cbs.has_active_app && s_cbs.has_app_settings) {
        char app_cfg_txt[64];
        snprintf(app_cfg_txt, sizeof(app_cfg_txt), "Config. %s",
                 s_cbs.active_app_name != NULL ? s_cbs.active_app_name : "App");
        lv_obj_t *btn_app_cfg = ui_flex_list_add_button(list, LV_SYMBOL_EDIT, app_cfg_txt);
        if (narrow) {
            lv_obj_set_style_pad_hor(btn_app_cfg, 6, 0);
            lv_obj_set_style_text_font(btn_app_cfg, &ui_font_10, 0);
        }
        lv_obj_set_style_bg_color(btn_app_cfg, lv_color_make(24, 52, 84), 0);
        lv_obj_set_style_border_color(btn_app_cfg, lv_color_make(0, 86, 165), 0);
        lv_obj_add_event_cb(btn_app_cfg, open_app_settings_cb, LV_EVENT_CLICKED, NULL);
    }

    lv_obj_t *btn_cfg = ui_flex_list_add_button(list, LV_SYMBOL_SETTINGS, "Configurações");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_cfg, 6, 0);
        lv_obj_set_style_text_font(btn_cfg, &ui_font_10, 0);
    }
    lv_obj_set_style_bg_color(btn_cfg, lv_color_make(32, 46, 68), 0);
    lv_obj_add_event_cb(btn_cfg, open_settings_cb, LV_EVENT_CLICKED, NULL);

    if (s_cbs.has_active_app) {
        lv_obj_t *btn_exit = ui_flex_list_add_button(list, LV_SYMBOL_HOME,
                                                     narrow ? "Sair p/ Launcher" : "Voltar ao Launcher");
        if (narrow) {
            lv_obj_set_style_pad_hor(btn_exit, 6, 0);
            lv_obj_set_style_text_font(btn_exit, &ui_font_10, 0);
        }
        lv_obj_set_style_bg_color(btn_exit, lv_color_make(72, 26, 30), 0);
        lv_obj_set_style_border_color(btn_exit, lv_color_make(160, 40, 40), 0);
        lv_obj_add_event_cb(btn_exit, exit_app_cb, LV_EVENT_CLICKED, NULL);
    }

    s_lbl_time = add_info_row(list, "Hora", "--:--:--", narrow);
    s_lbl_chip = add_info_row(list, "Chip", "ESP32-S3", narrow);
    s_lbl_temp = add_info_row(list, "Temp", "--", narrow);
    s_lbl_freq = add_info_row(list, "Freq", "--", narrow);

    uint8_t init_b = (s_cbs.get_brightness != NULL) ? s_cbs.get_brightness() : s_cbs.initial_brightness;
    if (init_b < 1U) init_b = 1U;
    if (init_b > 100U) init_b = 100U;
    char bright_buf[16];
    snprintf(bright_buf, sizeof(bright_buf), "%u%%", (unsigned)init_b);
    s_lbl_bright = add_info_row(list, "Brilho", bright_buf, narrow);

    s_lbl_ram = add_info_row(list, narrow ? "RAM" : "RAM Interna", "--", narrow);
    s_lbl_psram = add_info_row(list, "PSRAM", "--", narrow);
    s_lbl_flash = add_info_row(list, "Flash", "--", narrow);
    s_lbl_sd = add_info_row(list, narrow ? "SD" : "SD Card", "--", narrow);
    s_lbl_bat = add_info_row(list, "Bateria", "--", narrow);
    s_lbl_reset = add_info_row(list, narrow ? "Reset" : "Último Reset", "--", narrow);

    /* Slider de brilho na base (sincronizado com Tela e Rotação) */
    const ui_theme_t *th = ui_theme_get_active();
    s_slider_bright = lv_slider_create(parent);
    lv_slider_set_range(s_slider_bright, 1, 100);
    lv_slider_set_value(s_slider_bright, init_b, LV_ANIM_OFF);
    lv_obj_set_size(s_slider_bright, narrow ? (dw - 36) : 220, 8);
    lv_obj_set_style_bg_color(s_slider_bright, lv_color_hex(th->dot_inactive), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_slider_bright, lv_color_hex(th->accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_slider_bright, lv_color_hex(th->icon_color), LV_PART_KNOB);
    lv_obj_align(s_slider_bright, LV_ALIGN_BOTTOM_MID, 0, -9);
    lv_obj_set_ext_click_area(s_slider_bright, 10);
    lv_obj_add_event_cb(s_slider_bright, slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_slider_bright, slider_cb, LV_EVENT_RELEASED, NULL);

    refresh_cb(NULL);
    s_timer = lv_timer_create(refresh_cb, 1000, NULL);
}

void system_info_screen_deinit(void)
{
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    memset(&s_status_bar, 0, sizeof(s_status_bar));
    s_lbl_time = NULL;
    s_lbl_chip = NULL;
    s_lbl_temp = NULL;
    s_lbl_freq = NULL;
    s_lbl_bright = NULL;
    s_slider_bright = NULL;
    s_lbl_ram = NULL;
    s_lbl_psram = NULL;
    s_lbl_flash = NULL;
    s_lbl_sd = NULL;
    s_lbl_bat = NULL;
    s_lbl_reset = NULL;
}

void system_info_screen_refresh_now(void)
{
    refresh_cb(NULL);
}

phone_gps_status_t system_info_screen_get_rendered_gps_state(void)
{
    return ui_status_bar_get_rendered_gps_state(&s_status_bar);
}

#else
void system_info_screen_init(lv_obj_t *parent, const system_info_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void system_info_screen_deinit(void) {}
void system_info_screen_refresh_now(void) {}
phone_gps_status_t system_info_screen_get_rendered_gps_state(void) { return PHONE_GPS_DISCONNECTED; }
#endif
