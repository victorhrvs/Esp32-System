#include "system_info_screen.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"
#include "system_hal.h"
#include "ui_fonts.h"
#include "ble_service.h"
#include "ui_fonts.h"
#include "wifi_service.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_TESTING

static system_info_callbacks_t s_cbs = {0};
static lv_timer_t *s_timer = NULL;

static lv_obj_t *s_gps_icon = NULL;
static lv_obj_t *s_sd_icon = NULL;
static lv_obj_t *s_bt_icon = NULL;
static lv_obj_t *s_wifi_icon = NULL;
static phone_gps_status_t s_rendered_gps_state = PHONE_GPS_DISCONNECTED;

static lv_obj_t *s_lbl_time = NULL;
static lv_obj_t *s_lbl_chip = NULL;
static lv_obj_t *s_lbl_temp = NULL;
static lv_obj_t *s_lbl_freq = NULL;
static lv_obj_t *s_lbl_bright = NULL;
static lv_obj_t *s_lbl_ram = NULL;
static lv_obj_t *s_lbl_psram = NULL;
static lv_obj_t *s_lbl_flash = NULL;
static lv_obj_t *s_lbl_sd = NULL;
static lv_obj_t *s_lbl_bat = NULL;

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

    system_hal_info_t info;
    if (!system_hal_get_info(&info)) {
        return;
    }

    set_label_if_changed(s_lbl_chip, info.chip_name);

    snprintf(buf, sizeof(buf), "%u MHz", (unsigned)info.cpu_freq_mhz);
    set_label_if_changed(s_lbl_freq, buf);

    if (info.has_temp) {
        snprintf(buf, sizeof(buf), "%.1f C", info.chip_temp_c);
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
        snprintf(buf, sizeof(buf), "%.2f V", info.battery_voltage_v);
        set_label_if_changed(s_lbl_bat, buf);
    } else {
        set_label_if_changed(s_lbl_bat, "--");
    }

    if (s_gps_icon != NULL) {
        phone_gps_status_t gst = phone_sync_get_gps_status_now();
        s_rendered_gps_state = gst;
        if (gst == PHONE_GPS_VALID) {
            lv_obj_set_style_text_color(s_gps_icon, lv_color_make(0, 168, 89), 0);
            lv_obj_set_style_text_opa(s_gps_icon, LV_OPA_COVER, 0);
        } else if (gst == PHONE_GPS_CONNECTED_NO_FIX) {
            lv_obj_set_style_text_color(s_gps_icon, lv_color_make(255, 255, 255), 0);
            lv_obj_set_style_text_opa(s_gps_icon, LV_OPA_COVER, 0);
        } else {
            lv_obj_set_style_text_color(s_gps_icon, lv_color_make(255, 255, 255), 0);
            lv_obj_set_style_text_opa(s_gps_icon, LV_OPA_30, 0);
        }
    }
    if (s_sd_icon != NULL) {
        lv_obj_set_style_text_opa(s_sd_icon, info.sd_mounted ? LV_OPA_COVER : LV_OPA_30, 0);
    }
    if (s_bt_icon != NULL) {
        lv_obj_set_style_text_opa(s_bt_icon, ble_service_is_active() ? LV_OPA_COVER : LV_OPA_30, 0);
    }
    if (s_wifi_icon != NULL) {
        lv_obj_set_style_text_opa(s_wifi_icon, wifi_service_is_active() ? LV_OPA_COVER : LV_OPA_30, 0);
    }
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
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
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
        s_cbs.on_brightness_changed((uint8_t)v);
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

    lv_obj_set_style_bg_color(parent, lv_color_make(18, 18, 24), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    /* CabeÃ§alho */
    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_set_size(bar, dw, 26);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(bar, lv_color_make(30, 32, 44), 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, narrow ? 6 : 10, 0);
    lv_obj_set_style_pad_ver(bar, 0, 0);
    lv_obj_set_scrollable(bar, false);

    lv_obj_t *title = lv_label_create(bar);
    lv_label_set_text(title, "System Info");
    lv_obj_set_style_text_font(title, narrow ? &ui_font_12 : &ui_font_14, 0);
    lv_obj_set_style_text_color(title, lv_color_make(255, 255, 255), 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *icons = lv_obj_create(bar);
    lv_obj_set_size(icons, narrow ? 72 : 88, 20);
    lv_obj_align(icons, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_opa(icons, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(icons, 0, 0);
    lv_obj_set_style_pad_all(icons, 0, 0);
    lv_obj_set_scrollable(icons, false);
    lv_obj_set_flex_flow(icons, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(icons, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    const lv_font_t *icon_font = narrow ? &ui_font_10 : &ui_font_12;
    s_gps_icon = lv_label_create(icons);
    lv_label_set_text(s_gps_icon, LV_SYMBOL_GPS);
    lv_obj_set_style_text_font(s_gps_icon, icon_font, 0);
    lv_obj_set_style_text_color(s_gps_icon, lv_color_make(255, 255, 255), 0);
    lv_obj_set_style_text_opa(s_gps_icon, LV_OPA_30, 0);

    s_sd_icon = lv_label_create(icons);
    lv_label_set_text(s_sd_icon, LV_SYMBOL_SD_CARD);
    lv_obj_set_style_text_font(s_sd_icon, icon_font, 0);
    lv_obj_set_style_text_color(s_sd_icon, lv_color_make(255, 255, 255), 0);

    s_bt_icon = lv_label_create(icons);
    lv_label_set_text(s_bt_icon, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_font(s_bt_icon, icon_font, 0);
    lv_obj_set_style_text_color(s_bt_icon, lv_color_make(255, 255, 255), 0);

    s_wifi_icon = lv_label_create(icons);
    lv_label_set_text(s_wifi_icon, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(s_wifi_icon, icon_font, 0);
    lv_obj_set_style_text_color(s_wifi_icon, lv_color_make(255, 255, 255), 0);

    /* Lista rolÃ¡vel */
    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, narrow ? (dh - 56) : 118);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    /* BotÃµes de aÃ§Ã£o no topo da lista (sistema e apps) */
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

    lv_obj_t *btn_cfg = ui_flex_list_add_button(list, LV_SYMBOL_SETTINGS, "Configuracoes");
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

    char bright_buf[16];
    snprintf(bright_buf, sizeof(bright_buf), "%u%%", (unsigned)s_cbs.initial_brightness);
    s_lbl_bright = add_info_row(list, "Brilho", bright_buf, narrow);

    s_lbl_ram = add_info_row(list, narrow ? "RAM" : "RAM Interna", "--", narrow);
    s_lbl_psram = add_info_row(list, "PSRAM", "--", narrow);
    s_lbl_flash = add_info_row(list, "Flash", "--", narrow);
    s_lbl_sd = add_info_row(list, narrow ? "SD" : "SD Card", "--", narrow);
    s_lbl_bat = add_info_row(list, "Bateria", "--", narrow);

    /* Slider de brilho na base */
    lv_obj_t *slider = lv_slider_create(parent);
    lv_slider_set_range(slider, 1, 100);
    lv_slider_set_value(slider, s_cbs.initial_brightness, LV_ANIM_OFF);
    lv_obj_set_size(slider, narrow ? (dw - 36) : 220, 8);
    lv_obj_align(slider, LV_ALIGN_BOTTOM_MID, 0, -9);
    lv_obj_set_ext_click_area(slider, 10);
    lv_obj_add_event_cb(slider, slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    refresh_cb(NULL);
    s_timer = lv_timer_create(refresh_cb, 1000, NULL);
}

void system_info_screen_deinit(void)
{
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    s_gps_icon = NULL;
    s_sd_icon = NULL;
    s_bt_icon = NULL;
    s_wifi_icon = NULL;
    s_rendered_gps_state = PHONE_GPS_DISCONNECTED;
    s_lbl_time = NULL;
    s_lbl_chip = NULL;
    s_lbl_temp = NULL;
    s_lbl_freq = NULL;
    s_lbl_bright = NULL;
    s_lbl_ram = NULL;
    s_lbl_psram = NULL;
    s_lbl_flash = NULL;
    s_lbl_sd = NULL;
    s_lbl_bat = NULL;
}

void system_info_screen_refresh_now(void)
{
    refresh_cb(NULL);
}

phone_gps_status_t system_info_screen_get_rendered_gps_state(void)
{
    return s_rendered_gps_state;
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
