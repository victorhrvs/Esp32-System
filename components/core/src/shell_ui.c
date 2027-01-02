#include "shell_ui.h"
#include "ui_fonts.h"
#include "app_manager.h"
#include "ui_fonts.h"
#include "launcher_screen.h"
#include "ui_fonts.h"
#include "system_info_screen.h"
#include "ui_fonts.h"
#include "settings_screen.h"
#include "ui_fonts.h"
#include "bt_config_screen.h"
#include "ui_fonts.h"
#include "rotation_screen.h"
#include "theme_screen.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "advanced_settings_screen.h"
#include "ui_fonts.h"
#include "wifi_config_screen.h"
#include "ui_fonts.h"
#include "ble_scan_screen.h"
#include "ui_fonts.h"
#include "ota_screen.h"
#include "github_ota_screen.h"
#include "ui_fonts.h"
#include "wifi_log_screen.h"
#include "sd_log_screen.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"
#include "ui_status_bar.h"
#include "ota_service.h"
#include "ota_github.h"
#include "storage_service.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include <dirent.h>
#endif
#include "esp_log.h"
#include "ui_fonts.h"

int shell_ui_calc_sd_page_count(int total_items, int page_size)
{
    if (total_items <= 0 || page_size <= 0) {
        return 1;
    }
    return (total_items + page_size - 1) / page_size;
}

int shell_ui_clamp_sd_page(int page, int total_items, int page_size)
{
    int count = shell_ui_calc_sd_page_count(total_items, page_size);
    if (page < 0) {
        return 0;
    }
    if (page >= count) {
        return count - 1;
    }
    return page;
}

static const char *TAG = "shell_ui";

#define MAX_SUB_DEPTH     4
#define MAX_STRIP_COLS    (APP_MAX_PAGES + 2)
#define MAX_HOOKED_INDEVS 4

static void sd_modal_change_page(int delta);

static int32_t abs_i32(int32_t v)
{
    return (v < 0) ? -v : v;
}

shell_swipe_dir_t shell_evaluate_swipe(int32_t start_x, int32_t start_y,
                                       int32_t end_x, int32_t end_y)
{
    int32_t dx = end_x - start_x;
    int32_t dy = end_y - start_y;
    int32_t adx = abs_i32(dx);
    int32_t ady = abs_i32(dy);

    if (adx < SHELL_SWIPE_MIN_DX) {
        return SHELL_SWIPE_NONE;
    }
    if ((adx * 10) < (ady * 13)) {
        return SHELL_SWIPE_NONE;
    }
    return (dx < 0) ? SHELL_SWIPE_LEFT : SHELL_SWIPE_RIGHT;
}

void shell_swipe_tracker_reset(shell_swipe_tracker_t *tr)
{
    if (tr == NULL) {
        return;
    }
    memset(tr, 0, sizeof(*tr));
}

void shell_swipe_tracker_begin(shell_swipe_tracker_t *tr,
                               int32_t x, int32_t y, bool on_slider)
{
    if (tr == NULL) {
        return;
    }
    tr->active = true;
    tr->click_canceled = false;
    tr->start_x = x;
    tr->start_y = y;
    tr->last_x = x;
    tr->last_y = y;
    tr->lock = on_slider ? SHELL_GESTURE_LOCK_SLIDER : SHELL_GESTURE_LOCK_NONE;
}

bool shell_swipe_tracker_move(shell_swipe_tracker_t *tr, int32_t x, int32_t y)
{
    if (tr == NULL || !tr->active) {
        return false;
    }
    tr->last_x = x;
    tr->last_y = y;

    if (tr->lock != SHELL_GESTURE_LOCK_NONE) {
        return false;
    }

    int32_t adx = abs_i32(x - tr->start_x);
    int32_t ady = abs_i32(y - tr->start_y);

    if (adx >= SHELL_SWIPE_CANCEL_DIST && adx > ady) {
        tr->lock = SHELL_GESTURE_LOCK_HORIZONTAL;
        tr->click_canceled = true;
        return true;
    }
    if (ady >= SHELL_SWIPE_CANCEL_DIST && ady >= adx) {
        tr->lock = SHELL_GESTURE_LOCK_VERTICAL;
    }
    return false;
}

shell_swipe_dir_t shell_swipe_tracker_end(shell_swipe_tracker_t *tr,
                                          int32_t x, int32_t y)
{
    if (tr == NULL || !tr->active) {
        return SHELL_SWIPE_NONE;
    }
    (void)shell_swipe_tracker_move(tr, x, y);
    shell_swipe_dir_t dir = SHELL_SWIPE_NONE;
    if (tr->lock == SHELL_GESTURE_LOCK_HORIZONTAL) {
        dir = shell_evaluate_swipe(tr->start_x, tr->start_y, x, y);
    }
    tr->active = false;
    return dir;
}

#ifndef HOST_TESTING

static shell_ui_config_t s_cfg = {0};

static lv_obj_t *s_root = NULL;
static lv_obj_t *s_tileview = NULL;
static lv_obj_t *s_tiles[MAX_STRIP_COLS] = {0};
static int s_total_cols = 1;
static int s_current_col = 0;

/* Sub-telas empilhadas */
static shell_subscreen_t s_sub_stack[MAX_SUB_DEPTH];
static int s_sub_depth = 0;
static lv_obj_t *s_sub_overlay = NULL;
static ui_status_bar_t s_sub_status_bar;
static lv_timer_t *s_sub_status_timer = NULL;

/* Popup modal unico de confirmacao */
static lv_obj_t *s_confirm_box = NULL;
static ui_confirm_cb_t s_confirm_cb = NULL;
static void *s_confirm_user_data = NULL;
static lv_obj_t *s_sd_overlay = NULL;

/* Rastreamento sÃ­ncrono de swipe no indev (cancela clique de botÃ£o sem brigar com slider/lista) */
static shell_swipe_tracker_t s_tracker = {0};
static lv_indev_t *s_active_indev = NULL;
static lv_indev_t *s_hooked_indevs[MAX_HOOKED_INDEVS] = {0};
static lv_timer_t *s_swipe_poll_timer = NULL;

/* Foco adaptativo HID (visivel em teclado/joystick, oculto no touch) */
static lv_style_t s_focus_style;
static lv_style_t s_readonly_focus_style;
static lv_style_t s_slider_edit_style;
static bool s_focus_styles_inited = false;
static lv_obj_t *s_focused_obj = NULL;
static bool s_focus_visible = false;
static bool s_slider_editing = false;

/* Cursor de mouse BLE (criado sob demanda em lv_layer_sys) */
static lv_obj_t *s_mouse_cursor = NULL;
static lv_indev_t *s_mouse_indev = NULL;
static bool s_mouse_visible = false;
static int32_t s_mouse_x = 160;
static int32_t s_mouse_y = 86;
static uint8_t s_mouse_buttons = 0U;

/* Popup modal de passkey BLE (6 digitos) */
static lv_obj_t *s_passkey_popup = NULL;
static uint32_t s_passkey_last_val = 0U;
static uint8_t s_passkey_last_mac[6] = {0};
static bool s_passkey_has_mac = false;

static bool s_relayout_pending = false;

/* Estado de rotacao temporaria para teclado virtual em modo vertical */
static bool s_kbd_temp_rotated = false;
static app_orientation_t s_kbd_restore_orient = APP_ORIENTATION_SYSTEM;
static ui_keyboard_cb_t s_kbd_user_cb = NULL;
static void *s_kbd_user_data = NULL;

#define MAX_FOCUS_ITEMS 64

static void rebuild_strip(void);
static void rebuild_strip_at_col(int desired_col);
static void render_top_subscreen(void);
static void set_focus_obj(lv_obj_t *obj);
static int collect_sorted_focusables(lv_obj_t *root, hid_focus_item_t *out_list, int max_items);
static void ensure_focus_styles(void);
static void clear_focus_obj(void);
static void set_focus_visible(bool visible);
static void relayout_all_for_rotation(void);
static void async_relayout_cb(void *arg);

static bool is_obj_or_ancestor_slider(lv_obj_t *obj)
{
    lv_obj_t *cur = obj;
    while (cur != NULL) {
        if (lv_obj_check_type(cur, &lv_slider_class)) {
            return true;
        }
        cur = lv_obj_get_parent(cur);
    }
    return false;
}

static int32_t get_disp_w(void)
{
    lv_display_t *d = lv_display_get_default();
    int32_t w = (d != NULL) ? lv_display_get_horizontal_resolution(d) : 320;
    return (w > 0) ? w : 320;
}

static int32_t get_disp_h(void)
{
    lv_display_t *d = lv_display_get_default();
    int32_t h = (d != NULL) ? lv_display_get_vertical_resolution(d) : 172;
    return (h > 0) ? h : 172;
}

static bool should_suppress_shell_swipe(void)
{
    if (ui_keyboard_is_open()) {
        return true;
    }
    if (s_sub_depth > 0) {
        return false;
    }
    const app_desc_t *active = app_manager_get_active();
    if (active == NULL || !active->capture_touch_gestures) {
        return false;
    }
    return (s_current_col >= 1 && s_current_col <= (int)active->page_count);
}

static void on_launcher_open_app(const char *app_id)
{
    (void)shell_ui_open_app(app_id);
}

static void on_sys_brightness(uint8_t b, bool persist)
{
    if (s_cfg.on_set_brightness != NULL) {
        s_cfg.on_set_brightness(b, persist);
    }
}

static void on_display_settings_changed_cb(void)
{
    launcher_screen_refresh_status();
    system_info_screen_refresh_now();
    if (s_sub_overlay != NULL) {
        ui_status_bar_update(&s_sub_status_bar, NULL);
    }
    if (s_cfg.on_display_settings_changed != NULL) {
        s_cfg.on_display_settings_changed();
    }
}

static void on_sys_open_settings(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
}

static void on_sys_open_app_settings(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
}

static void on_sys_exit_app(void)
{
    shell_ui_exit_app();
}

static void on_settings_open_wifi_config(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_CONFIG);
}

static void on_settings_open_bt_config(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BT_CONFIG);
}

static void on_settings_open_ble(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
}

static void on_settings_open_rotation(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_ROTATION);
}

static void on_settings_open_themes(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_THEMES);
}

static void async_refresh_theme_cb(void *arg)
{
    (void)arg;
    shell_ui_refresh_theme();
}

static void on_theme_changed_cb(void)
{
    (void)lv_async_call(async_refresh_theme_cb, NULL);
}

static void on_settings_open_advanced(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_ADVANCED);
}

static void on_settings_open_ota(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_OTA);
}

static void on_settings_open_github_ota(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_GITHUB_OTA);
}

static uint16_t on_settings_toggle_rotation(void)
{
    uint16_t next = 90U;
    if (s_cfg.on_toggle_rotation != NULL) {
        next = s_cfg.on_toggle_rotation();
    }
    shell_ui_on_rotation_changed();
    return next;
}

static void on_settings_open_wifi_logs(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_LOGS);
}

static void on_settings_open_sd_logs(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SD_LOGS);
}

static void exit_warning_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "User confirmed exit from warning screen");
        shell_ui_exit_app();
    }
}

static void build_exit_warning_page(lv_obj_t *parent, const app_desc_t *app)
{
    int32_t dw = get_disp_w();
    int32_t dh = get_disp_h();
    bool narrow = (dw < 240);
    int32_t card_w = narrow ? (dw - 16) : ((dw > 40) ? (dw - 52) : dw);
    if (card_w > 268) card_w = 268;
    int32_t card_h = narrow ? 200 : ((dh > 44) ? (dh - 44) : dh);
    if (!narrow && card_h > 136) card_h = 136;

    lv_obj_set_style_bg_color(parent, lv_color_make(24, 16, 18), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, card_w, card_h);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_make(46, 22, 26), 0);
    lv_obj_set_style_border_color(card, lv_color_make(230, 70, 50), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_hor(card, narrow ? 8 : 12, 0);
    lv_obj_set_style_pad_ver(card, 8, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(card, narrow ? 10 : 8, 0);
    lv_obj_add_event_cb(card, exit_warning_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *icon = lv_label_create(card);
    lv_label_set_text(icon, LV_SYMBOL_WARNING);
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(icon, lv_color_make(255, 160, 0), 0);

    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text_fmt(title, "Sair de %s?", app != NULL ? app->name : "App");
    lv_obj_set_width(title, card_w - 16);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(title, narrow ? &ui_font_14 : &ui_font_16, 0);
    lv_obj_set_style_text_color(title, lv_color_make(255, 255, 255), 0);

    lv_obj_t *desc = lv_label_create(card);
    lv_label_set_text(desc, "Toque aqui para voltar ao Launcher");
    lv_obj_set_width(desc, card_w - 16);
    lv_obj_set_style_text_align(desc, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(desc, &ui_font_12, 0);
    lv_obj_set_style_text_color(desc, lv_color_make(235, 210, 210), 0);

    lv_obj_t *hint = lv_label_create(card);
    lv_label_set_text(hint, "Deslize <- para retornar sem pausar");
    lv_obj_set_width(hint, card_w - 16);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(hint, &ui_font_10, 0);
    lv_obj_set_style_text_color(hint, lv_color_make(190, 170, 175), 0);
}

static void sub_status_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_sub_overlay != NULL) {
        ui_status_bar_update(&s_sub_status_bar, NULL);
    }
}

static void clear_sub_overlay(void)
{
    shell_ui_close_sd_files_modal();
    shell_ui_close_confirm();
    clear_focus_obj();
    if (s_sub_status_timer != NULL) {
        lv_timer_del(s_sub_status_timer);
        s_sub_status_timer = NULL;
    }
    memset(&s_sub_status_bar, 0, sizeof(s_sub_status_bar));
    if (s_sub_depth > 0) {
        shell_subscreen_t cur = s_sub_stack[s_sub_depth - 1];
        if (cur == SHELL_SUBSCREEN_SETTINGS) {
            settings_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_WIFI_CONFIG) {
            wifi_config_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_BT_CONFIG) {
            bt_config_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_BLE_SCAN) {
            ble_scan_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_ROTATION) {
            rotation_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_THEMES) {
            theme_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_ADVANCED) {
            advanced_settings_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_OTA) {
            ota_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_GITHUB_OTA) {
            github_ota_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_WIFI_LOGS) {
            wifi_log_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_SD_LOGS) {
            sd_log_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_APP_SETTINGS) {
            const app_desc_t *app = app_manager_get_active();
            if (app != NULL && app->on_close_settings != NULL) {
                app->on_close_settings();
            }
        }
    }
    if (s_sub_overlay != NULL) {
        lv_obj_delete(s_sub_overlay);
        s_sub_overlay = NULL;
    }
}

int32_t shell_ui_get_subscreen_header_height(bool narrow)
{
    return narrow ? (UI_STATUS_BAR_HEIGHT_V + 24) : UI_STATUS_BAR_HEIGHT_H;
}

int32_t shell_ui_get_subscreen_body_height(void)
{
    int32_t dw = get_disp_w();
    int32_t dh = get_disp_h();
    bool narrow = (dw < 240);
    int32_t body_h = dh - shell_ui_get_subscreen_header_height(narrow);
    return (body_h > 0) ? body_h : dh;
}

static void render_top_subscreen(void)
{
    if (s_sub_status_timer != NULL) {
        lv_timer_del(s_sub_status_timer);
        s_sub_status_timer = NULL;
    }
    memset(&s_sub_status_bar, 0, sizeof(s_sub_status_bar));
    if (s_sub_overlay != NULL) {
        lv_obj_delete(s_sub_overlay);
        s_sub_overlay = NULL;
    }
    if (s_sub_depth <= 0 || s_root == NULL) {
        return;
    }

    shell_subscreen_t top = s_sub_stack[s_sub_depth - 1];
    const app_desc_t *active = app_manager_get_active();
    int32_t dw = get_disp_w();
    int32_t dh = get_disp_h();
    bool narrow = (dw < 240);
    int32_t hdr_h = shell_ui_get_subscreen_header_height(narrow);

    char app_title_buf[48];
    const char *sub_title = "";
    switch (top) {
        case SHELL_SUBSCREEN_SETTINGS:     sub_title = "Configurações"; break;
        case SHELL_SUBSCREEN_WIFI_CONFIG:  sub_title = "Configurar Wi-Fi"; break;
        case SHELL_SUBSCREEN_BT_CONFIG:    sub_title = "Config. Bluetooth"; break;
        case SHELL_SUBSCREEN_BLE_SCAN:     sub_title = "Buscar Bluetooth"; break;
        case SHELL_SUBSCREEN_ROTATION:     sub_title = "Tela e Rotação"; break;
        case SHELL_SUBSCREEN_THEMES:       sub_title = "Temas"; break;
        case SHELL_SUBSCREEN_ADVANCED:     sub_title = "Config. Avançadas"; break;
        case SHELL_SUBSCREEN_OTA:          sub_title = "Atualização OTA"; break;
        case SHELL_SUBSCREEN_GITHUB_OTA:   sub_title = narrow ? "OTA GitHub" : "Atualizar via GitHub"; break;
        case SHELL_SUBSCREEN_WIFI_LOGS:    sub_title = "Logs Wi-Fi"; break;
        case SHELL_SUBSCREEN_SD_LOGS:      sub_title = "Logs no SD"; break;
        case SHELL_SUBSCREEN_APP_SETTINGS:
            snprintf(app_title_buf, sizeof(app_title_buf), "Config. %s", active != NULL ? active->name : "App");
            sub_title = app_title_buf;
            break;
        default: break;
    }

    const ui_theme_t *th = ui_theme_get_active();
    s_sub_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_sub_overlay, dw, dh);
    lv_obj_align(s_sub_overlay, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_sub_overlay, lv_color_hex(th->bg_overlay), 0);
    lv_obj_set_style_bg_opa(s_sub_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_sub_overlay, 0, 0);
    lv_obj_set_style_radius(s_sub_overlay, 0, 0);
    lv_obj_set_style_pad_all(s_sub_overlay, 0, 0);
    lv_obj_set_scrollable(s_sub_overlay, false);

    if (narrow) {
        /* Vertical: status bar 22px (HH:MM + icones) + faixa de titulo 24px (sem botao voltar) */
        ui_status_bar_create(&s_sub_status_bar, s_sub_overlay, UI_STATUS_BAR_CLOCK_ONLY, NULL);

        lv_obj_t *title_bar = lv_obj_create(s_sub_overlay);
        lv_obj_set_size(title_bar, dw, 24);
        lv_obj_align(title_bar, LV_ALIGN_TOP_MID, 0, UI_STATUS_BAR_HEIGHT_V);
        lv_obj_set_style_bg_color(title_bar, lv_color_hex(th->bg_title_bar), 0);
        lv_obj_set_style_bg_opa(title_bar, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(title_bar, lv_color_hex(th->status_divider), 0);
        lv_obj_set_style_border_width(title_bar, 1, 0);
        lv_obj_set_style_border_side(title_bar, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_radius(title_bar, 0, 0);
        lv_obj_set_style_pad_hor(title_bar, 8, 0);
        lv_obj_set_style_pad_ver(title_bar, 0, 0);
        lv_obj_set_scrollable(title_bar, false);
        lv_obj_set_clickable(title_bar, false);

        lv_obj_t *title = lv_label_create(title_bar);
        lv_label_set_text(title, sub_title);
        lv_obj_set_width(title, dw - 16);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(title, &ui_font_12, 0);
        lv_obj_set_style_text_color(title, lv_color_hex(th->text_primary), 0);
        lv_obj_align(title, LV_ALIGN_CENTER, 0, 0);
    } else {
        /* Horizontal: barra unica 26px (titulo + icones monocromaticos, sem botao voltar) */
        ui_status_bar_create(&s_sub_status_bar, s_sub_overlay, UI_STATUS_BAR_TITLE, sub_title);
    }
    s_sub_status_timer = lv_timer_create(sub_status_timer_cb, 1000, NULL);

    lv_obj_t *body = lv_obj_create(s_sub_overlay);
    lv_obj_set_size(body, dw, dh - hdr_h);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_scrollable(body, false);

    if (top == SHELL_SUBSCREEN_SETTINGS) {
        settings_screen_callbacks_t scbs = {
            .on_open_wifi_config = on_settings_open_wifi_config,
            .on_open_bt_config = on_settings_open_bt_config,
            .on_open_rotation = on_settings_open_rotation,
            .on_open_advanced = on_settings_open_advanced,
        };
        settings_screen_init(body, &scbs);
    } else if (top == SHELL_SUBSCREEN_WIFI_CONFIG) {
        wifi_config_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_BT_CONFIG) {
        bt_config_screen_callbacks_t bcbs = {
            .on_open_ble_scan = on_settings_open_ble,
        };
        bt_config_screen_init(body, &bcbs);
    } else if (top == SHELL_SUBSCREEN_BLE_SCAN) {
        ble_scan_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_ROTATION) {
        rotation_screen_callbacks_t rcbs = {
            .get_brightness = s_cfg.get_brightness,
            .set_brightness = on_sys_brightness,
            .has_sensor = s_cfg.has_rotation_sensor,
            .get_auto_rotation = s_cfg.get_auto_rotation,
            .set_auto_rotation = s_cfg.set_auto_rotation,
            .get_rotation = s_cfg.get_rotation,
            .on_toggle_rotation = on_settings_toggle_rotation,
            .on_display_settings_changed = on_display_settings_changed_cb,
            .on_open_themes = on_settings_open_themes,
        };
        rotation_screen_init(body, &rcbs);
    } else if (top == SHELL_SUBSCREEN_THEMES) {
        theme_screen_callbacks_t tcbs = {
            .on_theme_changed = on_theme_changed_cb,
        };
        theme_screen_init(body, &tcbs);
    } else if (top == SHELL_SUBSCREEN_ADVANCED) {
        advanced_settings_callbacks_t acbs = {
            .on_open_ota = on_settings_open_ota,
            .on_open_github_ota = on_settings_open_github_ota,
            .on_open_wifi_logs = on_settings_open_wifi_logs,
            .on_open_sd_logs = on_settings_open_sd_logs,
        };
        advanced_settings_screen_init(body, &acbs);
    } else if (top == SHELL_SUBSCREEN_OTA) {
        ota_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_GITHUB_OTA) {
        github_ota_screen_callbacks_t gcbs = {
            .on_open_wifi_config = on_settings_open_wifi_config,
        };
        github_ota_screen_init(body, &gcbs);
    } else if (top == SHELL_SUBSCREEN_WIFI_LOGS) {
        wifi_log_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_SD_LOGS) {
        sd_log_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_APP_SETTINGS) {
        if (active != NULL && active->on_open_settings != NULL) {
            active->on_open_settings(body);
        }
    }
}

static void destroy_current_strip(void)
{
    clear_focus_obj();
    const app_desc_t *active = app_manager_get_active();
    if (active != NULL && active->on_destroy_page != NULL) {
        for (uint8_t i = 0; i < active->page_count; i++) {
            active->on_destroy_page(i);
        }
    }
    launcher_screen_deinit();
    system_info_screen_deinit();
    if (s_tileview != NULL) {
        lv_obj_delete(s_tileview);
        s_tileview = NULL;
    }
    memset(s_tiles, 0, sizeof(s_tiles));
}

static void rebuild_strip(void)
{
    rebuild_strip_at_col(-1);
}

static void rebuild_strip_at_col(int desired_col)
{
    if (s_root == NULL) {
        return;
    }
    destroy_current_strip();

    const app_desc_t *active = app_manager_get_active();

    s_tileview = lv_tileview_create(s_root);
    lv_obj_set_size(s_tileview, get_disp_w(), get_disp_h());
    lv_obj_align(s_tileview, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_tileview, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_pad_all(s_tileview, 0, 0);
    lv_obj_set_style_border_width(s_tileview, 0, 0);
    lv_obj_set_scrollbar_mode(s_tileview, LV_SCROLLBAR_MODE_OFF);
    /* NavegaÃ§Ã£o horizontal controlada exclusivamente pelo detector de swipe (zero tearing) */
    lv_obj_set_scrollable(s_tileview, false);

    system_info_callbacks_t sys_cbs = {
        .active_app_name = (active != NULL) ? active->name : NULL,
        .has_app_settings = (active != NULL && active->on_open_settings != NULL),
        .has_active_app = (active != NULL),
        .initial_brightness = (s_cfg.get_brightness != NULL) ? s_cfg.get_brightness() : 60U,
        .get_brightness = s_cfg.get_brightness,
        .on_brightness_changed = on_sys_brightness,
        .on_open_settings = on_sys_open_settings,
        .on_open_app_settings = on_sys_open_app_settings,
        .on_exit_app = on_sys_exit_app,
    };

    if (active == NULL) {
        /* Launcher: [0..K-1] <-> [K: System Info] */
        int k = launcher_screen_get_page_count();
        if (k > (MAX_STRIP_COLS - 1)) {
            k = MAX_STRIP_COLS - 1;
        }
        s_total_cols = k + 1;

        for (int i = 0; i < k; i++) {
            s_tiles[i] = lv_tileview_add_tile(s_tileview, (uint8_t)i, 0, LV_DIR_NONE);
            launcher_screen_create_page(s_tiles[i], i, k, on_launcher_open_app, on_sys_open_settings);
        }

        s_tiles[k] = lv_tileview_add_tile(s_tileview, (uint8_t)k, 0, LV_DIR_NONE);
        system_info_screen_init(s_tiles[k], &sys_cbs);

        int col = (desired_col < 0) ? 0 : desired_col;
        if (col >= s_total_cols) col = s_total_cols - 1;
        s_current_col = col;
        lv_obj_set_tile_id(s_tileview, (uint32_t)col, 0, LV_ANIM_OFF);
    } else {
        /* Active App: [0: Exit App warning] <-> [1..N: App Pages] <-> [N+1: System Info] */
        int n = active->page_count;
        if (n < 1) n = 1;
        if (n > APP_MAX_PAGES) n = APP_MAX_PAGES;
        s_total_cols = n + 2;

        s_tiles[0] = lv_tileview_add_tile(s_tileview, 0, 0, LV_DIR_NONE);
        build_exit_warning_page(s_tiles[0], active);

        for (int i = 0; i < n; i++) {
            int col = i + 1;
            s_tiles[col] = lv_tileview_add_tile(s_tileview, (uint8_t)col, 0, LV_DIR_NONE);
            lv_obj_set_style_bg_color(s_tiles[col], lv_color_make(0, 0, 0), 0);
            lv_obj_set_style_bg_opa(s_tiles[col], LV_OPA_COVER, 0);
            lv_obj_set_style_pad_all(s_tiles[col], 0, 0);
            lv_obj_set_style_border_width(s_tiles[col], 0, 0);
            lv_obj_set_scrollable(s_tiles[col], false);
            if (active->on_create_page != NULL) {
                active->on_create_page((uint8_t)i, s_tiles[col]);
            }
        }

        s_tiles[n + 1] = lv_tileview_add_tile(s_tileview, (uint8_t)(n + 1), 0, LV_DIR_NONE);
        system_info_screen_init(s_tiles[n + 1], &sys_cbs);

        /* Abre sempre na pÃ¡gina 1 do app (Col 1) ou preserva desired_col */
        int col = (desired_col < 0) ? 1 : desired_col;
        if (col >= s_total_cols) col = s_total_cols - 1;
        s_current_col = col;
        lv_obj_set_tile_id(s_tileview, (uint32_t)col, 0, LV_ANIM_OFF);
    }
}

static void relayout_all_for_rotation(void)
{
    if (s_root == NULL) {
        return;
    }
    int32_t dw = get_disp_w();
    int32_t dh = get_disp_h();

    bool was_on_sys_info = (s_current_col == (s_total_cols - 1));
    int prev_col = s_current_col;
    rebuild_strip_at_col(was_on_sys_info ? 999 : prev_col);

    const app_desc_t *active = app_manager_get_active();
    if (active != NULL && active->on_orientation_changed != NULL) {
        active->on_orientation_changed(dw, dh);
    }

    if (s_sub_depth > 0) {
        clear_sub_overlay();
        render_top_subscreen();
    }

    if (s_mouse_x >= dw) s_mouse_x = dw - 1;
    if (s_mouse_y >= dh) s_mouse_y = dh - 1;
    if (s_mouse_x < 0) s_mouse_x = 0;
    if (s_mouse_y < 0) s_mouse_y = 0;
    if (s_mouse_cursor != NULL) {
        lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
    }

    if (s_passkey_popup != NULL) {
        uint32_t pk = s_passkey_last_val;
        uint8_t mac_copy[6];
        bool has_mac = s_passkey_has_mac;
        if (has_mac) {
            memcpy(mac_copy, s_passkey_last_mac, 6);
        }
        shell_ui_show_passkey_popup(pk, has_mac ? mac_copy : NULL);
    }
}

static void async_relayout_cb(void *arg)
{
    (void)arg;
    if (!s_relayout_pending) {
        return;
    }
    s_relayout_pending = false;
    relayout_all_for_rotation();
}

static bool is_indev_still_registered(lv_indev_t *target)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev != NULL) {
        if (indev == target) {
            return true;
        }
        indev = lv_indev_get_next(indev);
    }
    return false;
}

static void indev_gesture_event_cb(lv_event_t *e)
{
    lv_indev_t *indev = (lv_indev_t *)lv_event_get_target(e);
    if (indev == NULL) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        set_focus_visible(false);
        ui_keyboard_on_touch_activity();
        lv_obj_t *hit = (lv_obj_t *)lv_event_get_param(e);
        lv_point_t pt = {0, 0};
        lv_indev_get_point(indev, &pt);
        if (s_cfg.on_user_activity != NULL) {
            s_cfg.on_user_activity();
        }
        if (should_suppress_shell_swipe()) {
            shell_swipe_tracker_reset(&s_tracker);
            s_active_indev = NULL;
            return;
        }
        s_active_indev = indev;
        shell_swipe_tracker_begin(&s_tracker, pt.x, pt.y, is_obj_or_ancestor_slider(hit));
    } else if (code == LV_EVENT_RELEASED) {
        if (should_suppress_shell_swipe()) {
            shell_swipe_tracker_reset(&s_tracker);
            s_active_indev = NULL;
            return;
        }
        if (s_tracker.active && s_active_indev == indev) {
            lv_point_t pt = {0, 0};
            lv_indev_get_point(indev, &pt);
            (void)shell_swipe_tracker_move(&s_tracker, pt.x, pt.y);
            if (s_tracker.lock == SHELL_GESTURE_LOCK_HORIZONTAL) {
                /* Cancela RELEASED/SHORT_CLICKED/CLICKED no botao antes da entrega */
                lv_indev_reset(indev, NULL);
                shell_swipe_dir_t dir = shell_swipe_tracker_end(&s_tracker, pt.x, pt.y);
                s_active_indev = NULL;
                if (dir != SHELL_SWIPE_NONE) {
                    shell_ui_navigate_swipe(dir);
                }
            } else {
                shell_swipe_tracker_reset(&s_tracker);
                s_active_indev = NULL;
            }
        }
    } else if (code == LV_EVENT_DELETE) {
        for (int i = 0; i < MAX_HOOKED_INDEVS; i++) {
            if (s_hooked_indevs[i] == indev) {
                s_hooked_indevs[i] = NULL;
            }
        }
        if (s_active_indev == indev) {
            s_active_indev = NULL;
            shell_swipe_tracker_reset(&s_tracker);
        }
    }
}

static void attach_pointer_indevs(void)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev != NULL) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            bool already = false;
            int free_slot = -1;
            for (int i = 0; i < MAX_HOOKED_INDEVS; i++) {
                if (s_hooked_indevs[i] == indev) {
                    already = true;
                    break;
                }
                if (s_hooked_indevs[i] == NULL && free_slot < 0) {
                    free_slot = i;
                }
            }
            if (!already && free_slot >= 0) {
                lv_indev_add_event_cb(indev, indev_gesture_event_cb, LV_EVENT_ALL, NULL);
                s_hooked_indevs[free_slot] = indev;
            }
        }
        indev = lv_indev_get_next(indev);
    }
}

static void detach_pointer_indevs(void)
{
    for (int i = 0; i < MAX_HOOKED_INDEVS; i++) {
        if (s_hooked_indevs[i] != NULL) {
            if (is_indev_still_registered(s_hooked_indevs[i])) {
                (void)lv_indev_remove_event_cb_with_user_data(s_hooked_indevs[i], indev_gesture_event_cb, NULL);
            }
            s_hooked_indevs[i] = NULL;
        }
    }
    s_active_indev = NULL;
    shell_swipe_tracker_reset(&s_tracker);
}

static void swipe_poll_timer_cb(lv_timer_t *t)
{
    (void)t;
    attach_pointer_indevs();

    if (should_suppress_shell_swipe()) {
        if (s_tracker.active) {
            shell_swipe_tracker_reset(&s_tracker);
        }
        s_active_indev = NULL;
        lv_indev_t *indev = lv_indev_get_next(NULL);
        while (indev != NULL) {
            if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER &&
                lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED) {
                set_focus_visible(false);
                ui_keyboard_on_touch_activity();
                if (s_cfg.on_user_activity != NULL) {
                    s_cfg.on_user_activity();
                }
                break;
            }
            indev = lv_indev_get_next(indev);
        }
        return;
    }

    if (s_active_indev != NULL && !is_indev_still_registered(s_active_indev)) {
        s_active_indev = NULL;
        shell_swipe_tracker_reset(&s_tracker);
    }

    if (s_active_indev == NULL) {
        lv_indev_t *indev = lv_indev_get_next(NULL);
        while (indev != NULL) {
            if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER &&
                lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED) {
                set_focus_visible(false);
                lv_point_t pt = {0, 0};
                lv_indev_get_point(indev, &pt);
                if (s_cfg.on_user_activity != NULL) {
                    s_cfg.on_user_activity();
                }
                s_active_indev = indev;
                shell_swipe_tracker_begin(&s_tracker, pt.x, pt.y, false);
                break;
            }
            indev = lv_indev_get_next(indev);
        }
        return;
    }

    lv_indev_state_t st = lv_indev_get_state(s_active_indev);
    lv_point_t pt = {0, 0};
    lv_indev_get_point(s_active_indev, &pt);

    if (st == LV_INDEV_STATE_PRESSED) {
        if (s_cfg.on_user_activity != NULL) {
            s_cfg.on_user_activity();
        }
        if (shell_swipe_tracker_move(&s_tracker, pt.x, pt.y)) {
            /* Cancelamento imediato ao cruzar 12px horizontais (tira LV_STATE_PRESSED e scroll) */
            lv_indev_reset(s_active_indev, NULL);
            lv_indev_wait_release(s_active_indev);
        }
    } else if (s_tracker.active) {
        shell_swipe_dir_t dir = shell_swipe_tracker_end(&s_tracker, pt.x, pt.y);
        s_active_indev = NULL;
        if (dir != SHELL_SWIPE_NONE) {
            shell_ui_navigate_swipe(dir);
        }
    }
}

static void hook_app_started(const app_desc_t *app)
{
    (void)app;
    while (s_sub_depth > 0) {
        clear_sub_overlay();
        s_sub_depth--;
    }
    rebuild_strip();
    s_relayout_pending = false;
}

static void hook_app_stopped(const app_desc_t *app)
{
    if (app != NULL && app->on_destroy_page != NULL) {
        for (uint8_t i = 0; i < app->page_count; i++) {
            app->on_destroy_page(i);
        }
    }
    while (s_sub_depth > 0) {
        clear_sub_overlay();
        s_sub_depth--;
    }
    if (s_cfg.on_set_orientation != NULL) {
        s_cfg.on_set_orientation(APP_ORIENTATION_SYSTEM);
    }
    rebuild_strip();
}

static void hook_activity(void)
{
    if (s_cfg.on_user_activity != NULL) {
        s_cfg.on_user_activity();
    }
}

static void hook_goto_page(uint8_t page_index)
{
    if (s_sub_depth == 0) {
        shell_ui_goto_col(1 + (int)page_index);
    }
}

static void hook_open_app_settings(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
}

static void hook_set_orientation(app_orientation_t orient)
{
    if (s_cfg.on_set_orientation != NULL) {
        s_cfg.on_set_orientation(orient);
    }
    if (s_tileview != NULL) {
        shell_ui_on_rotation_changed();
    }
}

static bool hook_get_multitouch(app_multitouch_state_t *out)
{
    if (out == NULL) {
        return false;
    }
    if (s_cfg.get_multitouch != NULL) {
        return s_cfg.get_multitouch(out);
    }
    return false;
}

void shell_ui_init(const shell_ui_config_t *cfg)
{
    ui_fonts_init();
    ui_theme_init();
    lv_display_t *default_disp = lv_display_get_default();
    if (default_disp != NULL) {
        lv_theme_t *th = lv_theme_default_init(default_disp,
                                               lv_palette_main(LV_PALETTE_BLUE),
                                               lv_palette_main(LV_PALETTE_RED),
                                               true,
                                               &ui_font_12);
        lv_display_set_theme(default_disp, th);
    }
    if (cfg != NULL) {
        s_cfg = *cfg;
    } else {
        memset(&s_cfg, 0, sizeof(s_cfg));
    }

    app_manager_hooks_t hooks = {
        .on_app_started = hook_app_started,
        .on_app_stopped = hook_app_stopped,
        .on_activity = hook_activity,
        .on_goto_page = hook_goto_page,
        .on_open_app_settings = hook_open_app_settings,
        .on_set_orientation = hook_set_orientation,
        .on_get_multitouch = hook_get_multitouch,
    };
    app_manager_init(&hooks);

    s_root = lv_screen_active();
    lv_obj_clean(s_root);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(ui_theme_get_active()->bg_overlay), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_root, false);

    s_sub_depth = 0;
    s_sub_overlay = NULL;
    ensure_focus_styles();
    rebuild_strip();

    attach_pointer_indevs();
    if (s_swipe_poll_timer == NULL) {
        s_swipe_poll_timer = lv_timer_create(swipe_poll_timer_cb, 16, NULL);
    }
    ESP_LOGI(TAG, "Shell UI initialized");
}

void shell_ui_refresh_launcher(void)
{
    if (app_manager_get_active() == NULL && s_sub_depth == 0) {
        rebuild_strip();
    }
}

void shell_ui_refresh_theme(void)
{
    if (s_root == NULL) {
        return;
    }
    ui_flex_list_refresh_theme();
    if (s_focus_styles_inited) {
        lv_style_set_outline_color(&s_focus_style, lv_color_hex(ui_theme_get_active()->accent));
        lv_obj_report_style_change(&s_focus_style);
    }
    lv_obj_set_style_bg_color(s_root, lv_color_hex(ui_theme_get_active()->bg_overlay), 0);

    int saved_col = s_current_col;
    int saved_focus = shell_ui_get_focus_index();
    bool had_sub = (s_sub_depth > 0);

    if (app_manager_get_active() == NULL) {
        rebuild_strip_at_col(saved_col);
    }
    if (had_sub) {
        clear_sub_overlay();
        render_top_subscreen();
        if (saved_focus >= 0 && s_sub_overlay != NULL) {
            hid_focus_item_t items[24];
            int cnt = collect_sorted_focusables(s_sub_overlay, items, 24);
            if (cnt > 0) {
                int idx = (saved_focus < cnt) ? saved_focus : (cnt - 1);
                set_focus_obj((lv_obj_t *)items[idx].user_ptr);
            }
        }
    }
}

void shell_ui_on_rotation_changed(void)
{
    shell_ui_close_sd_files_modal();
    if (s_root == NULL || s_relayout_pending) {
        return;
    }
    s_relayout_pending = true;
    (void)lv_async_call(async_relayout_cb, NULL);
}

void shell_ui_deinit(void)
{
    s_relayout_pending = false;
    shell_ui_close_sd_files_modal();
    shell_ui_close_confirm();
    shell_ui_close_keyboard();
    shell_ui_hide_passkey_popup();
    shell_ui_set_mouse_visible(false);
    clear_focus_obj();
    if (s_swipe_poll_timer != NULL) {
        lv_timer_del(s_swipe_poll_timer);
        s_swipe_poll_timer = NULL;
    }
    detach_pointer_indevs();
    while (s_sub_depth > 0) {
        clear_sub_overlay();
        s_sub_depth--;
    }
    destroy_current_strip();
    s_root = NULL;
}

bool shell_ui_open_app(const char *app_id)
{
    return app_manager_launch(app_id);
}

void shell_ui_exit_app(void)
{
    if (app_manager_get_active() != NULL) {
        (void)app_manager_stop_active();
    } else {
        shell_ui_goto_col(0);
    }
}

void shell_ui_goto_col(int col)
{
    if (s_tileview == NULL) {
        return;
    }
    if (col < 0) col = 0;
    if (col >= s_total_cols) col = s_total_cols - 1;
    if (col != s_current_col) {
        clear_focus_obj();
    }
    s_current_col = col;
    lv_obj_set_tile_id(s_tileview, (uint32_t)col, 0, LV_ANIM_OFF);
}

void shell_ui_navigate_swipe(shell_swipe_dir_t dir)
{
    if (dir == SHELL_SWIPE_NONE) {
        return;
    }
    if (s_sub_depth > 0) {
        if (dir == SHELL_SWIPE_RIGHT) {
            shell_ui_pop_subscreen();
        }
        return;
    }
    if (dir == SHELL_SWIPE_RIGHT && s_current_col > 0) {
        shell_ui_goto_col(s_current_col - 1);
    } else if (dir == SHELL_SWIPE_LEFT && s_current_col < (s_total_cols - 1)) {
        shell_ui_goto_col(s_current_col + 1);
    }
}

void shell_ui_push_subscreen(shell_subscreen_t sub)
{
    if (sub == SHELL_SUBSCREEN_NONE) {
        return;
    }
    if ((sub == SHELL_SUBSCREEN_OTA || sub == SHELL_SUBSCREEN_GITHUB_OTA) &&
        app_manager_get_active() != NULL) {
        /* Encerra app ativo para liberar RAM, tasks e radios antes do OTA */
        (void)app_manager_stop_active();
        shell_ui_goto_col(s_total_cols - 1);
        s_sub_stack[0] = SHELL_SUBSCREEN_SETTINGS;
        s_sub_depth = 1;
    }
    if (s_sub_depth >= MAX_SUB_DEPTH) {
        return;
    }
    /* Desativa tela anterior sem remover da pilha */
    if (s_sub_depth > 0) {
        shell_subscreen_t prev = s_sub_stack[s_sub_depth - 1];
        if (prev == SHELL_SUBSCREEN_SETTINGS) settings_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_WIFI_CONFIG) wifi_config_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_BLE_SCAN) ble_scan_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_OTA) ota_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_GITHUB_OTA) github_ota_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_WIFI_LOGS) wifi_log_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_SD_LOGS) sd_log_screen_deinit();
    }
    s_sub_stack[s_sub_depth++] = sub;
    render_top_subscreen();
}

void shell_ui_pop_subscreen(void)
{
    if (s_sub_depth <= 0 || ota_service_is_busy()) {
        return;
    }
    clear_sub_overlay();
    s_sub_depth--;
    if (s_sub_depth > 0) {
        render_top_subscreen();
    }
}

void shell_ui_handle_home_button(void)
{
    if (ota_service_is_busy()) {
        ESP_LOGW(TAG, "Ignoring HOME button while OTA flash write is active");
        return;
    }
    shell_ui_close_keyboard();
    while (s_sub_depth > 0) {
        clear_sub_overlay();
        s_sub_depth--;
    }
    if (app_manager_get_active() != NULL) {
        (void)app_manager_stop_active();
    } else {
        shell_ui_goto_col(0);
    }
}

int shell_ui_get_current_col(void) { return s_current_col; }
int shell_ui_get_total_cols(void) { return s_total_cols; }
int shell_ui_get_subscreen_depth(void) { return s_sub_depth; }
shell_subscreen_t shell_ui_get_top_subscreen(void)
{
    return (s_sub_depth > 0) ? s_sub_stack[s_sub_depth - 1] : SHELL_SUBSCREEN_NONE;
}
bool shell_ui_wants_keep_screen_on(void)
{
    ota_status_t ost;
    ota_service_get_status(&ost);
    if (ost.state == OTA_STATE_READY ||
        ost.state == OTA_STATE_UPLOADING ||
        ost.state == OTA_STATE_SUCCESS ||
        ota_service_is_log_active() ||
        ota_service_is_sd_log_session_active()) {
        return true;
    }

    ota_gh_status_t ghst;
    ota_github_get_status(&ghst);
    if (ghst.state == OTA_GH_STATE_CONNECTING_WIFI ||
        ghst.state == OTA_GH_STATE_CHECKING ||
        ghst.state == OTA_GH_STATE_DOWNLOADING ||
        ghst.state == OTA_GH_STATE_SUCCESS) {
        return true;
    }

    return false;
}

static void ensure_focus_styles(void)
{
    if (s_focus_styles_inited) {
        return;
    }
    lv_style_init(&s_focus_style);
    lv_style_set_outline_width(&s_focus_style, 2);
    lv_style_set_outline_color(&s_focus_style, lv_color_hex(ui_theme_get_active()->accent));
    lv_style_set_outline_pad(&s_focus_style, 1);
    lv_style_set_outline_opa(&s_focus_style, LV_OPA_COVER);

    lv_style_init(&s_readonly_focus_style);
    lv_style_set_outline_width(&s_readonly_focus_style, 2);
    lv_style_set_outline_color(&s_readonly_focus_style, lv_color_make(115, 130, 160));
    lv_style_set_outline_pad(&s_readonly_focus_style, 1);
    lv_style_set_outline_opa(&s_readonly_focus_style, LV_OPA_COVER);

    lv_style_init(&s_slider_edit_style);
    lv_style_set_outline_width(&s_slider_edit_style, 2);
    lv_style_set_outline_color(&s_slider_edit_style, lv_color_make(255, 160, 0));
    lv_style_set_outline_pad(&s_slider_edit_style, 2);
    lv_style_set_outline_opa(&s_slider_edit_style, LV_OPA_COVER);

    s_focus_styles_inited = true;
}

static void focus_obj_delete_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        lv_obj_t *deleted = (lv_obj_t *)lv_event_get_target(e);
        if (deleted == s_focused_obj) {
            s_focused_obj = NULL;
            s_slider_editing = false;
        }
    }
}

static void apply_focus_style(lv_obj_t *obj)
{
    if (obj == NULL || !s_focus_styles_inited) {
        return;
    }
    lv_obj_remove_style(obj, &s_focus_style, 0);
    lv_obj_remove_style(obj, &s_readonly_focus_style, 0);
    lv_obj_remove_style(obj, &s_slider_edit_style, 0);
    if (!s_focus_visible) {
        return;
    }
    if (s_slider_editing) {
        lv_obj_add_style(obj, &s_slider_edit_style, 0);
    } else if (!lv_obj_is_clickable(obj)) {
        lv_obj_add_style(obj, &s_readonly_focus_style, 0);
    } else {
        lv_obj_add_style(obj, &s_focus_style, 0);
    }
}

static void clear_focus_obj(void)
{
    if (s_focused_obj != NULL) {
        if (s_focus_styles_inited) {
            lv_obj_remove_style(s_focused_obj, &s_focus_style, 0);
            lv_obj_remove_style(s_focused_obj, &s_readonly_focus_style, 0);
            lv_obj_remove_style(s_focused_obj, &s_slider_edit_style, 0);
        }
        (void)lv_obj_remove_event_cb(s_focused_obj, focus_obj_delete_cb);
        s_focused_obj = NULL;
    }
    s_slider_editing = false;
}

static void set_focus_obj(lv_obj_t *obj)
{
    ensure_focus_styles();
    if (s_focused_obj == obj) {
        apply_focus_style(obj);
        if (obj != NULL) {
            lv_obj_scroll_to_view_recursive(obj, LV_ANIM_OFF);
        }
        return;
    }
    clear_focus_obj();
    if (obj != NULL) {
        s_focused_obj = obj;
        lv_obj_add_event_cb(obj, focus_obj_delete_cb, LV_EVENT_DELETE, NULL);
        apply_focus_style(obj);
        lv_obj_scroll_to_view_recursive(obj, LV_ANIM_OFF);
    }
}

static void set_focus_visible(bool visible)
{
    if (s_focus_visible == visible) {
        return;
    }
    s_focus_visible = visible;
    if (!visible) {
        s_slider_editing = false;
    }
    if (s_focused_obj != NULL) {
        apply_focus_style(s_focused_obj);
    }
}

static bool is_focusable_widget(lv_obj_t *obj)
{
    if (obj == NULL || lv_obj_is_hidden(obj)) {
        return false;
    }
    if (lv_obj_has_state(obj, LV_STATE_DISABLED)) {
        return false;
    }
    if (lv_obj_check_type(obj, &lv_button_class) ||
        lv_obj_check_type(obj, &lv_msgbox_footer_button_class) ||
        lv_obj_check_type(obj, &lv_msgbox_header_button_class)) {
        return lv_obj_is_clickable(obj) || ui_flex_list_is_item(obj);
    }
    if (lv_obj_check_type(obj, &lv_switch_class) ||
        lv_obj_check_type(obj, &lv_slider_class)) {
        return lv_obj_is_clickable(obj);
    }
    return false;
}

static lv_obj_t *find_enclosing_scrollable(lv_obj_t *obj, lv_obj_t *stop_root)
{
    lv_obj_t *cur = (obj != NULL) ? lv_obj_get_parent(obj) : NULL;
    while (cur != NULL && cur != stop_root) {
        if (lv_obj_is_scrollable(cur)) {
            return cur;
        }
        cur = lv_obj_get_parent(cur);
    }
    return NULL;
}

static void collect_focusables_rec(lv_obj_t *node,
                                   lv_obj_t *root,
                                   hid_focus_item_t *out_list,
                                   int *out_count,
                                   int max_items)
{
    if (node == NULL || *out_count >= max_items || lv_obj_is_hidden(node)) {
        return;
    }
    if (is_focusable_widget(node)) {
        lv_area_t a;
        lv_obj_get_coords(node, &a);
        int32_t cx = (a.x1 + a.x2) / 2;
        int32_t cy = (a.y1 + a.y2) / 2;
        lv_obj_t *scr = find_enclosing_scrollable(node, root);

        hid_focus_item_t *it = &out_list[(*out_count)++];
        it->cx = cx;
        it->cy = cy;
        it->clickable = lv_obj_is_clickable(node);
        it->user_ptr = node;
        if (scr != NULL) {
            lv_area_t sa;
            lv_obj_get_coords(scr, &sa);
            it->scroll_group_id = (uintptr_t)scr;
            it->group_y = sa.y1;
            it->group_x = sa.x1;
        } else {
            it->scroll_group_id = 0U;
            it->group_y = cy;
            it->group_x = 0;
        }
        return;
    }
    uint32_t cnt = lv_obj_get_child_count(node);
    for (uint32_t i = 0; i < cnt && *out_count < max_items; i++) {
        collect_focusables_rec(lv_obj_get_child(node, (int32_t)i), root, out_list, out_count, max_items);
    }
}

static int collect_sorted_focusables(lv_obj_t *root, hid_focus_item_t *out_list, int max_items)
{
    if (root == NULL || out_list == NULL || max_items <= 0) {
        return 0;
    }
    lv_obj_update_layout(root);
    int count = 0;
    collect_focusables_rec(root, root, out_list, &count, max_items);
    hid_focus_sort_items(out_list, count);
    return count;
}

static lv_obj_t *find_active_msgbox(void)
{
    lv_obj_t *top = lv_layer_top();
    uint32_t cnt = lv_obj_get_child_count(top);
    for (int32_t i = (int32_t)cnt - 1; i >= 0; i--) {
        lv_obj_t *c = lv_obj_get_child(top, i);
        if (lv_obj_check_type(c, &lv_msgbox_class)) {
            return c;
        }
        if (lv_obj_check_type(c, &lv_msgbox_backdrop_class)) {
            uint32_t bcnt = lv_obj_get_child_count(c);
            for (int32_t j = (int32_t)bcnt - 1; j >= 0; j--) {
                lv_obj_t *mc = lv_obj_get_child(c, j);
                if (lv_obj_check_type(mc, &lv_msgbox_class)) {
                    return mc;
                }
            }
        }
    }
    return NULL;
}

static lv_obj_t *get_active_focus_root(void)
{
    if (s_passkey_popup != NULL) {
        return s_passkey_popup;
    }
    if (s_sd_overlay != NULL) {
        return s_sd_overlay;
    }
    lv_obj_t *mb = find_active_msgbox();
    if (mb != NULL) {
        return mb;
    }
    if (s_sub_depth > 0 && s_sub_overlay != NULL) {
        return s_sub_overlay;
    }
    if (s_current_col >= 0 && s_current_col < s_total_cols && s_tiles[s_current_col] != NULL) {
        return s_tiles[s_current_col];
    }
    return s_root;
}

static void adjust_slider_by_step(lv_obj_t *slider, int dir_sign)
{
    int32_t min_v = lv_slider_get_min_value(slider);
    int32_t max_v = lv_slider_get_max_value(slider);
    int32_t range = max_v - min_v;
    int32_t step = (range + 10) / 20; /* 5% rounded */
    if (step < 1) {
        step = 1;
    }
    int32_t cur = lv_slider_get_value(slider);
    int32_t next = cur + (dir_sign * step);
    if (next < min_v) next = min_v;
    if (next > max_v) next = max_v;
    if (next != cur) {
        lv_slider_set_value(slider, next, LV_ANIM_OFF);
        (void)lv_obj_send_event(slider, LV_EVENT_VALUE_CHANGED, NULL);
    }
}

void shell_ui_handle_hid_event(const hid_event_t *ev)
{
    if (ev == NULL || ev->action == HID_ACTION_NONE) {
        return;
    }
    if (s_cfg.on_user_activity != NULL) {
        s_cfg.on_user_activity();
    }

    if (ui_keyboard_is_open()) {
        if (ev->pressed) {
            (void)ui_keyboard_handle_hid_event(ev);
        }
        return;
    }

    const app_desc_t *active = app_manager_get_active();
    bool on_app_page = (active != NULL && s_sub_depth == 0 && s_current_col >= 1 && s_current_col <= active->page_count);

    if (!ev->pressed) {
        if (on_app_page) {
            (void)app_manager_dispatch_hid(ev);
        }
        return;
    }

    if (s_passkey_popup != NULL) {
        if (ev->action == HID_ACTION_BACK || ev->action == HID_ACTION_ENTER) {
            shell_ui_hide_passkey_popup();
        }
        return;
    }

    if (shell_ui_is_sd_files_modal_open()) {
        if (ev->action == HID_ACTION_BACK) {
            shell_ui_close_sd_files_modal();
            return;
        }
        if (ev->action == HID_ACTION_HOME) {
            shell_ui_close_sd_files_modal();
            shell_ui_handle_home_button();
            return;
        }
        if (ev->action == HID_ACTION_PAGE_PREV) {
            sd_modal_change_page(-1);
            return;
        }
        if (ev->action == HID_ACTION_PAGE_NEXT) {
            sd_modal_change_page(1);
            return;
        }
    }

    if (s_slider_editing && s_focused_obj != NULL && lv_obj_check_type(s_focused_obj, &lv_slider_class)) {
        if (ev->action == HID_ACTION_LEFT) {
            adjust_slider_by_step(s_focused_obj, -1);
            return;
        }
        if (ev->action == HID_ACTION_RIGHT) {
            adjust_slider_by_step(s_focused_obj, 1);
            return;
        }
        if (ev->action == HID_ACTION_ENTER || ev->action == HID_ACTION_BACK) {
            (void)lv_obj_send_event(s_focused_obj, LV_EVENT_RELEASED, NULL);
            s_slider_editing = false;
            apply_focus_style(s_focused_obj);
            return;
        }
        return;
    }

    if (on_app_page && app_manager_dispatch_hid(ev)) {
        return;
    }

    if (ev->action == HID_ACTION_HOME) {
        shell_ui_handle_home_button();
        return;
    }

    if (ev->action == HID_ACTION_PAGE_PREV) {
        if (s_sub_depth == 0 && s_current_col > 0) {
            shell_ui_goto_col(s_current_col - 1);
        }
        return;
    }
    if (ev->action == HID_ACTION_PAGE_NEXT) {
        if (s_sub_depth == 0 && s_current_col < (s_total_cols - 1)) {
            shell_ui_goto_col(s_current_col + 1);
        }
        return;
    }

    if (ev->action == HID_ACTION_BACK) {
        lv_obj_t *mb = find_active_msgbox();
        hid_back_context_t bctx = {
            .has_modal = (s_passkey_popup != NULL || mb != NULL),
            .editing_slider = s_slider_editing,
            .ota_busy = ota_service_is_busy(),
            .sub_depth = s_sub_depth,
            .app_active = (active != NULL),
            .current_col = s_current_col,
            .exit_confirm_col = 0,
            .first_app_col = 1,
        };
        hid_back_outcome_t outcome = hid_resolve_back_action(&bctx);
        switch (outcome) {
            case HID_BACK_CLOSE_MODAL:
                if (s_passkey_popup != NULL) {
                    shell_ui_hide_passkey_popup();
                } else if (mb != NULL) {
                    clear_focus_obj();
                    lv_msgbox_close(mb);
                }
                break;
            case HID_BACK_EXIT_SLIDER_EDIT:
                if (s_focused_obj != NULL) {
                    (void)lv_obj_send_event(s_focused_obj, LV_EVENT_RELEASED, NULL);
                }
                s_slider_editing = false;
                apply_focus_style(s_focused_obj);
                break;
            case HID_BACK_POP_SUBSCREEN:
                shell_ui_pop_subscreen();
                break;
            case HID_BACK_PREV_PAGE:
                shell_ui_goto_col(s_current_col - 1);
                break;
            case HID_BACK_OPEN_EXIT_CONFIRM:
                shell_ui_goto_col(0);
                break;
            case HID_BACK_CANCEL_EXIT_CONFIRM:
                shell_ui_goto_col(1);
                break;
            default:
                break;
        }
        return;
    }

    lv_obj_t *focus_root = get_active_focus_root();
    hid_focus_item_t items[MAX_FOCUS_ITEMS];
    int count = collect_sorted_focusables(focus_root, items, MAX_FOCUS_ITEMS);

    int cur_idx = -1;
    for (int i = 0; i < count; i++) {
        if ((lv_obj_t *)items[i].user_ptr == s_focused_obj) {
            cur_idx = i;
            break;
        }
    }

    if (ev->action == HID_ACTION_UP || ev->action == HID_ACTION_DOWN ||
        ev->action == HID_ACTION_LEFT || ev->action == HID_ACTION_RIGHT) {
        set_focus_visible(true);
        hid_focus_move_t mv = hid_focus_step(items, count, cur_idx, ev->action);
        if (mv.kind == HID_FOCUS_MOVE_TO && mv.target_index >= 0 && mv.target_index < count) {
            set_focus_obj((lv_obj_t *)items[mv.target_index].user_ptr);
        } else if ((mv.kind == HID_FOCUS_MOVE_EDGE_LEFT || mv.kind == HID_FOCUS_MOVE_EDGE_RIGHT) &&
                   s_sub_depth == 0 && s_sd_overlay == NULL && find_active_msgbox() == NULL) {
            int target_col = s_current_col + (mv.kind == HID_FOCUS_MOVE_EDGE_RIGHT ? 1 : -1);
            if (target_col >= 0 && target_col < s_total_cols) {
                shell_ui_goto_col(target_col);
                hid_focus_item_t new_items[MAX_FOCUS_ITEMS];
                int new_count = collect_sorted_focusables(get_active_focus_root(), new_items, MAX_FOCUS_ITEMS);
                if (new_count > 0) {
                    set_focus_visible(true);
                    set_focus_obj((lv_obj_t *)new_items[0].user_ptr);
                }
            }
        }
        return;
    }

    if (ev->action == HID_ACTION_ENTER) {
        if (active != NULL && s_sub_depth == 0 && s_current_col == 0) {
            shell_ui_exit_app();
            return;
        }
        set_focus_visible(true);
        if (cur_idx < 0) {
            if (count > 0) {
                set_focus_obj((lv_obj_t *)items[0].user_ptr);
            }
            return;
        }
        lv_obj_t *target = (lv_obj_t *)items[cur_idx].user_ptr;
        if (!lv_obj_is_clickable(target)) {
            return; /* Item somente-leitura: ENTER e no-op silencioso */
        }
        if (lv_obj_check_type(target, &lv_slider_class)) {
            s_slider_editing = true;
            apply_focus_style(target);
        } else if (lv_obj_check_type(target, &lv_switch_class)) {
            if (lv_obj_has_state(target, LV_STATE_CHECKED)) {
                lv_obj_remove_state(target, LV_STATE_CHECKED);
            } else {
                lv_obj_add_state(target, LV_STATE_CHECKED);
            }
            (void)lv_obj_send_event(target, LV_EVENT_VALUE_CHANGED, NULL);
        } else {
            bool had_modal = (find_active_msgbox() != NULL);
            (void)lv_obj_send_event(target, LV_EVENT_CLICKED, NULL);
            if (!had_modal) {
                lv_obj_t *mb = find_active_msgbox();
                if (mb != NULL) {
                    hid_focus_item_t mb_items[MAX_FOCUS_ITEMS];
                    int mb_count = collect_sorted_focusables(mb, mb_items, MAX_FOCUS_ITEMS);
                    if (mb_count > 0) {
                        set_focus_visible(true);
                        set_focus_obj((lv_obj_t *)mb_items[0].user_ptr);
                    }
                }
            }
        }
    }
}

static void ble_mouse_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = s_mouse_x;
    data->point.y = s_mouse_y;
    data->state = (s_mouse_buttons & 0x01U) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static lv_obj_t *find_scrollable_under(lv_obj_t *node)
{
    if (node == NULL) {
        return NULL;
    }
    if (!lv_obj_is_hidden(node) && lv_obj_is_scrollable(node)) {
        lv_dir_t dir = lv_obj_get_scroll_dir(node);
        if ((dir & LV_DIR_VER) != 0) {
            return node;
        }
    }
    uint32_t cnt = lv_obj_get_child_count(node);
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *found = find_scrollable_under(lv_obj_get_child(node, (int32_t)i));
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

void shell_ui_set_mouse_visible(bool visible)
{
    if (visible == s_mouse_visible) {
        return;
    }
    s_mouse_visible = visible;
    if (visible) {
        if (s_mouse_cursor == NULL) {
            s_mouse_cursor = lv_label_create(lv_layer_sys());
            lv_label_set_text(s_mouse_cursor, LV_SYMBOL_GPS);
            lv_obj_set_style_text_font(s_mouse_cursor, &ui_font_12, 0);
            lv_obj_set_style_text_color(s_mouse_cursor, lv_color_make(0, 220, 255), 0);
            lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
        }
        if (s_mouse_indev == NULL) {
            s_mouse_indev = lv_indev_create();
            lv_indev_set_type(s_mouse_indev, LV_INDEV_TYPE_POINTER);
            lv_indev_set_read_cb(s_mouse_indev, ble_mouse_read_cb);
            attach_pointer_indevs();
        }
    } else {
        if (s_mouse_indev != NULL) {
            if (s_active_indev == s_mouse_indev) {
                s_active_indev = NULL;
                shell_swipe_tracker_reset(&s_tracker);
            }
            for (int i = 0; i < MAX_HOOKED_INDEVS; i++) {
                if (s_hooked_indevs[i] == s_mouse_indev) {
                    s_hooked_indevs[i] = NULL;
                }
            }
            lv_indev_delete(s_mouse_indev);
            s_mouse_indev = NULL;
        }
        if (s_mouse_cursor != NULL) {
            lv_obj_delete(s_mouse_cursor);
            s_mouse_cursor = NULL;
        }
        s_mouse_buttons = 0U;
    }
}

bool shell_ui_is_mouse_visible(void)
{
    return s_mouse_visible;
}

void shell_ui_get_mouse_pos(int32_t *out_x, int32_t *out_y)
{
    if (out_x != NULL) *out_x = s_mouse_x;
    if (out_y != NULL) *out_y = s_mouse_y;
}

void shell_ui_handle_mouse_report(int16_t dx, int16_t dy, int8_t wheel, uint8_t buttons)
{
    if (!s_mouse_visible) {
        shell_ui_set_mouse_visible(true);
    }
    if (s_cfg.on_user_activity != NULL) {
        s_cfg.on_user_activity();
    }
    int32_t max_x = get_disp_w() - 1;
    int32_t max_y = get_disp_h() - 1;
    s_mouse_x += dx;
    s_mouse_y += dy;
    if (s_mouse_x < 0) s_mouse_x = 0;
    if (s_mouse_x > max_x) s_mouse_x = max_x;
    if (s_mouse_y < 0) s_mouse_y = 0;
    if (s_mouse_y > max_y) s_mouse_y = max_y;
    s_mouse_buttons = buttons;

    if (s_mouse_cursor != NULL) {
        lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
    }
    if (wheel != 0) {
        lv_obj_t *scr = find_scrollable_under(get_active_focus_root());
        if (scr != NULL) {
            lv_obj_scroll_by(scr, 0, (int32_t)wheel * 24, LV_ANIM_OFF);
        }
    }
}

static void passkey_cancel_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        shell_ui_hide_passkey_popup();
    }
}

void shell_ui_show_passkey_popup(uint32_t passkey, const uint8_t mac[6])
{
    s_passkey_last_val = passkey;
    if (mac != NULL) {
        memcpy(s_passkey_last_mac, mac, 6);
        s_passkey_has_mac = true;
    } else {
        s_passkey_has_mac = false;
    }

    shell_ui_hide_passkey_popup();
    int32_t dw = get_disp_w();
    bool narrow = (dw < 240);
    int32_t popup_w = narrow ? (dw - 12) : 260;
    int32_t popup_h = narrow ? 168 : 126;

    s_passkey_popup = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_passkey_popup, popup_w, popup_h);
    lv_obj_center(s_passkey_popup);
    lv_obj_set_style_bg_color(s_passkey_popup, lv_color_make(24, 28, 40), 0);
    lv_obj_set_style_border_color(s_passkey_popup, lv_color_make(0, 140, 255), 0);
    lv_obj_set_style_border_width(s_passkey_popup, 2, 0);
    lv_obj_set_style_radius(s_passkey_popup, 10, 0);
    lv_obj_set_style_pad_hor(s_passkey_popup, 8, 0);
    lv_obj_set_style_pad_ver(s_passkey_popup, 8, 0);
    lv_obj_set_flex_flow(s_passkey_popup, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_passkey_popup, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_passkey_popup, narrow ? 8 : 4, 0);
    lv_obj_set_scrollable(s_passkey_popup, false);

    lv_obj_t *t = lv_label_create(s_passkey_popup);
    lv_label_set_text(t, "Parear Bluetooth");
    lv_obj_set_width(t, popup_w - 16);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(t, &ui_font_14, 0);
    lv_obj_set_style_text_color(t, lv_color_make(255, 255, 255), 0);

    lv_obj_t *code = lv_label_create(s_passkey_popup);
    lv_label_set_text_fmt(code, "%06lu", (unsigned long)(passkey % 1000000UL));
    lv_obj_set_style_text_font(code, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(code, lv_color_make(255, 200, 0), 0);

    lv_obj_t *hint = lv_label_create(s_passkey_popup);
    if (s_passkey_has_mac) {
        lv_label_set_text_fmt(hint,
                              narrow ? "Digite (%02X:%02X) + Enter"
                                     : "Digite no disp. (%02X:%02X) + Enter",
                              s_passkey_last_mac[4], s_passkey_last_mac[5]);
    } else {
        lv_label_set_text(hint, "Digite no teclado + Enter");
    }
    lv_obj_set_width(hint, popup_w - 16);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(hint, &ui_font_10, 0);
    lv_obj_set_style_text_color(hint, lv_color_make(190, 200, 220), 0);

    lv_obj_t *btn = lv_button_create(s_passkey_popup);
    lv_obj_set_size(btn, 92, 24);
    lv_obj_set_style_bg_color(btn, lv_color_make(55, 58, 76), 0);
    lv_obj_set_style_radius(btn, 6, 0);
    lv_obj_add_event_cb(btn, passkey_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "Fechar");
    lv_obj_set_style_text_font(bl, &ui_font_10, 0);
    lv_obj_center(bl);
}

void shell_ui_hide_passkey_popup(void)
{
    if (s_passkey_popup != NULL) {
        clear_focus_obj();
        lv_obj_delete(s_passkey_popup);
        s_passkey_popup = NULL;
    }
}

bool shell_ui_is_passkey_popup_visible(void)
{
    return s_passkey_popup != NULL;
}

bool shell_ui_is_focus_visible(void)
{
    return s_focus_visible && (s_focused_obj != NULL);
}

bool shell_ui_is_focused_clickable(void)
{
    return s_focus_visible && (s_focused_obj != NULL) && lv_obj_is_clickable(s_focused_obj);
}

bool shell_ui_is_slider_editing(void)
{
    return s_slider_editing;
}

int shell_ui_get_focus_index(void)
{
    if (s_focused_obj == NULL) {
        return -1;
    }
    hid_focus_item_t items[MAX_FOCUS_ITEMS];
    int count = collect_sorted_focusables(get_active_focus_root(), items, MAX_FOCUS_ITEMS);
    for (int i = 0; i < count; i++) {
        if ((lv_obj_t *)items[i].user_ptr == s_focused_obj) {
            return i;
        }
    }
    return -1;
}

int shell_ui_get_focus_count(void)
{
    hid_focus_item_t items[MAX_FOCUS_ITEMS];
    return collect_sorted_focusables(get_active_focus_root(), items, MAX_FOCUS_ITEMS);
}

static void shell_kbd_done_trampoline(bool confirmed, const char *text, void *user_data)
{
    (void)user_data;
    ui_keyboard_cb_t cb = s_kbd_user_cb;
    void *ud = s_kbd_user_data;
    bool restore = s_kbd_temp_rotated;
    app_orientation_t restore_orient = s_kbd_restore_orient;

    s_kbd_user_cb = NULL;
    s_kbd_user_data = NULL;
    s_kbd_temp_rotated = false;
    s_kbd_restore_orient = APP_ORIENTATION_SYSTEM;

    if (restore && s_cfg.on_set_orientation != NULL) {
        s_cfg.on_set_orientation(restore_orient);
        if (s_root != NULL) {
            lv_obj_invalidate(s_root);
        }
    }

    if (cb != NULL) {
        cb(confirmed, text, ud);
    }
}

bool shell_ui_show_keyboard(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data)
{
    if (opts == NULL) {
        return false;
    }
    if (ui_keyboard_is_open()) {
        shell_ui_close_keyboard();
    }

    s_kbd_temp_rotated = false;
    s_kbd_restore_orient = APP_ORIENTATION_SYSTEM;

    if (get_disp_w() < 240 && ui_keyboard_needs_landscape(opts->mode) && s_cfg.on_set_orientation != NULL) {
        uint16_t rot = (s_cfg.get_rotation != NULL) ? s_cfg.get_rotation() : 0U;
        if (rot == 0U) {
            s_kbd_restore_orient = APP_ORIENTATION_PORTRAIT_0;
        } else if (rot == 180U) {
            s_kbd_restore_orient = APP_ORIENTATION_PORTRAIT_180;
        } else {
            s_kbd_restore_orient = APP_ORIENTATION_SYSTEM;
        }
        s_kbd_temp_rotated = true;
        s_cfg.on_set_orientation(APP_ORIENTATION_LANDSCAPE);
    }

    s_kbd_user_cb = cb;
    s_kbd_user_data = user_data;
    if (!ui_keyboard_open(opts, shell_kbd_done_trampoline, NULL)) {
        if (s_kbd_temp_rotated && s_cfg.on_set_orientation != NULL) {
            s_cfg.on_set_orientation(s_kbd_restore_orient);
        }
        s_kbd_temp_rotated = false;
        s_kbd_user_cb = NULL;
        s_kbd_user_data = NULL;
        return false;
    }
    return true;
}

void shell_ui_close_keyboard(void)
{
    if (ui_keyboard_is_open()) {
        ui_keyboard_close(false);
    }
}

bool shell_ui_is_keyboard_open(void)
{
    return ui_keyboard_is_open();
}

void shell_ui_handle_text_input(char ch)
{
    hid_event_t ev = {
        .action = HID_ACTION_TEXT_CHAR,
        .source = HID_SRC_KEYBOARD,
        .pressed = true,
        .is_repeat = false,
        .text_char = ch,
    };
    shell_ui_handle_hid_event(&ev);
}

static void confirm_box_delete_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        if ((lv_obj_t *)lv_event_get_target(e) == s_confirm_box) {
            s_confirm_box = NULL;
            s_confirm_cb = NULL;
            s_confirm_user_data = NULL;
        }
    }
}

static void confirm_action_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    bool confirmed = ((intptr_t)lv_event_get_user_data(e) != 0);
    ui_confirm_cb_t cb = s_confirm_cb;
    void *ud = s_confirm_user_data;
    lv_obj_t *mb = s_confirm_box;
    s_confirm_box = NULL;
    s_confirm_cb = NULL;
    s_confirm_user_data = NULL;
    clear_focus_obj();
    if (mb != NULL) {
        lv_msgbox_close(mb);
    }
    if (cb != NULL) {
        cb(confirmed, ud);
    }
}

bool shell_ui_show_confirm(const ui_confirm_opts_t *opts, ui_confirm_cb_t cb, void *user_data)
{
    if (opts == NULL || s_confirm_box != NULL) {
        return false;
    }
    int32_t dw = get_disp_w();
    bool narrow = (dw < 240);

    s_confirm_cb = cb;
    s_confirm_user_data = user_data;

    lv_obj_t *mb = lv_msgbox_create(NULL);
    s_confirm_box = mb;
    lv_obj_add_event_cb(mb, confirm_box_delete_cb, LV_EVENT_DELETE, NULL);
    lv_obj_set_width(mb, narrow ? 160 : 250);
    lv_msgbox_add_title(mb, opts->title != NULL ? opts->title : "Confirmar");
    lv_msgbox_add_text(mb, opts->message != NULL ? opts->message : "Deseja continuar?");

    const char *cancel_txt = (opts->cancel_label != NULL && opts->cancel_label[0] != '\0')
                                 ? opts->cancel_label
                                 : "Cancelar";
    const char *confirm_txt = (opts->confirm_label != NULL && opts->confirm_label[0] != '\0')
                                  ? opts->confirm_label
                                  : "Excluir";

    lv_obj_t *btn_cancel = lv_msgbox_add_footer_button(mb, cancel_txt);
    lv_obj_set_style_bg_color(btn_cancel, lv_color_make(55, 58, 74), 0);
    lv_obj_add_event_cb(btn_cancel, confirm_action_cb, LV_EVENT_CLICKED, (void *)(intptr_t)0);

    lv_obj_t *btn_confirm = lv_msgbox_add_footer_button(mb, confirm_txt);
    lv_obj_set_style_bg_color(btn_confirm,
                              opts->destructive ? lv_color_make(190, 30, 30) : lv_color_make(0, 120, 215),
                              0);
    lv_obj_add_event_cb(btn_confirm, confirm_action_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    lv_obj_center(mb);
    if (s_focus_visible) {
        set_focus_obj(btn_cancel);
    }
    return true;
}

void shell_ui_close_confirm(void)
{
    if (s_confirm_box != NULL) {
        lv_obj_t *mb = s_confirm_box;
        s_confirm_box = NULL;
        s_confirm_cb = NULL;
        s_confirm_user_data = NULL;
        clear_focus_obj();
        lv_msgbox_close(mb);
    }
}

bool shell_ui_is_confirm_open(void)
{
    return (s_confirm_box != NULL);
}

/* --- Visualizador modal paginado de arquivos do SD (RAM O(1)) --- */

static lv_obj_t *s_sd_title_lbl = NULL;
static lv_obj_t *s_sd_list = NULL;
static lv_obj_t *s_sd_btn_prev = NULL;
static lv_obj_t *s_sd_btn_next = NULL;
static lv_obj_t *s_sd_btn_close = NULL;
static char s_sd_title_base[40] = "Arquivos no SD";
static char s_sd_filter[24] = "";
static int s_sd_page = 0;
static int s_sd_total = 0;
static int s_sd_page_count = 1;

static bool sd_name_matches_filter(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return false;
    }
    if (s_sd_filter[0] == '\0') {
        return true;
    }
    size_t nl = strlen(name);
    size_t fl = strlen(s_sd_filter);
    return (nl >= fl && strcmp(name + (nl - fl), s_sd_filter) == 0);
}

static void sd_modal_populate_page(void)
{
    if (s_sd_list == NULL) {
        return;
    }
    clear_focus_obj();
    lv_obj_clean(s_sd_list);

    int start_idx = s_sd_page * SHELL_SD_MODAL_PAGE_SIZE;
    int end_idx = start_idx + SHELL_SD_MODAL_PAGE_SIZE;
    int total = 0;
    int shown = 0;
    bool narrow = (get_disp_w() < 240);

    if (!storage_service_sdcard_is_mounted()) {
        lv_obj_t *lbl = lv_label_create(s_sd_list);
        lv_label_set_text(lbl, "Cartão SD não montado");
        lv_obj_set_style_text_color(lbl, lv_color_make(255, 110, 110), 0);
        lv_obj_set_style_text_font(lbl, &ui_font_10, 0);
        s_sd_total = 0;
        s_sd_page_count = 1;
        s_sd_page = 0;
    } else {
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
        if (storage_service_sdcard_lock(1000)) {
            const char *mp = storage_service_sdcard_get_mount_point();
            DIR *dir = (mp != NULL) ? opendir(mp) : NULL;
            if (dir == NULL) {
                lv_obj_t *lbl = lv_label_create(s_sd_list);
                lv_label_set_text(lbl, "Erro ao abrir SD");
                lv_obj_set_style_text_color(lbl, lv_color_make(255, 110, 110), 0);
                lv_obj_set_style_text_font(lbl, &ui_font_10, 0);
            } else {
                struct dirent *ent;
                while ((ent = readdir(dir)) != NULL) {
                    if (!sd_name_matches_filter(ent->d_name)) {
                        continue;
                    }
                    if (total >= start_idx && total < end_idx) {
                        lv_obj_t *item = ui_flex_list_add_button(s_sd_list, LV_SYMBOL_FILE, ent->d_name);
                        lv_obj_set_style_pad_ver(item, narrow ? 3 : 4, 0);
                        lv_obj_set_style_pad_hor(item, 6, 0);
                        lv_obj_set_style_text_font(item, &ui_font_10, 0);
                        shown++;
                    }
                    total++;
                }
                closedir(dir);
            }
            storage_service_sdcard_unlock();
        }
#else
        /* Lista deterministica de 25 arquivos no Simulador PC para validar paginacao */
        for (int i = 0; i < 25; i++) {
            char name[48];
            if (i % 3 == 0) {
                snprintf(name, sizeof(name), "2026-12-28 08-%02d-01.csv.uploaded", i);
            } else if (i % 5 == 0) {
                snprintf(name, sizeof(name), "2026-12-28 08-%02d-01 Desligado.csv", i);
            } else {
                snprintf(name, sizeof(name), "2026-12-28 08-%02d-01.csv", i);
            }
            if (!sd_name_matches_filter(name)) {
                continue;
            }
            if (total >= start_idx && total < end_idx) {
                lv_obj_t *item = ui_flex_list_add_button(s_sd_list, LV_SYMBOL_FILE, name);
                lv_obj_set_style_pad_ver(item, narrow ? 3 : 4, 0);
                lv_obj_set_style_pad_hor(item, 6, 0);
                lv_obj_set_style_text_font(item, &ui_font_10, 0);
                shown++;
            }
            total++;
        }
#endif
        s_sd_total = total;
        s_sd_page_count = shell_ui_calc_sd_page_count(s_sd_total, SHELL_SD_MODAL_PAGE_SIZE);
        s_sd_page = shell_ui_clamp_sd_page(s_sd_page, s_sd_total, SHELL_SD_MODAL_PAGE_SIZE);

        if (total == 0) {
            lv_obj_t *lbl = lv_label_create(s_sd_list);
            lv_label_set_text(lbl, "Nenhum arquivo encontrado");
            lv_obj_set_style_text_color(lbl, lv_color_make(180, 185, 200), 0);
            lv_obj_set_style_text_font(lbl, &ui_font_10, 0);
        } else if (shown == 0 && s_sd_page * SHELL_SD_MODAL_PAGE_SIZE < s_sd_total) {
            /* Reposicionamento defensivo se arquivos foram removidos */
            sd_modal_populate_page();
            return;
        }
    }

    if (s_sd_title_lbl != NULL) {
        char title_buf[72];
        if (s_sd_total > 0) {
            snprintf(title_buf, sizeof(title_buf), "%s (%d/%d · %d)",
                     s_sd_title_base, s_sd_page + 1, s_sd_page_count, s_sd_total);
        } else {
            snprintf(title_buf, sizeof(title_buf), "%s", s_sd_title_base);
        }
        lv_label_set_text(s_sd_title_lbl, title_buf);
    }
    if (s_sd_btn_prev != NULL) {
        if (s_sd_page <= 0) {
            lv_obj_add_state(s_sd_btn_prev, LV_STATE_DISABLED);
        } else {
            lv_obj_remove_state(s_sd_btn_prev, LV_STATE_DISABLED);
        }
    }
    if (s_sd_btn_next != NULL) {
        if (s_sd_page + 1 >= s_sd_page_count) {
            lv_obj_add_state(s_sd_btn_next, LV_STATE_DISABLED);
        } else {
            lv_obj_remove_state(s_sd_btn_next, LV_STATE_DISABLED);
        }
    }
    lv_obj_scroll_to_y(s_sd_list, 0, LV_ANIM_OFF);
    if (s_focus_visible && s_sd_btn_close != NULL) {
        set_focus_obj(s_sd_btn_close);
    }
}

static void sd_modal_change_page(int delta)
{
    if (s_sd_overlay == NULL) {
        return;
    }
    int next = shell_ui_clamp_sd_page(s_sd_page + delta, s_sd_total, SHELL_SD_MODAL_PAGE_SIZE);
    if (next == s_sd_page) {
        return;
    }
    s_sd_page = next;
    sd_modal_populate_page();
}

static void sd_modal_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    intptr_t act = (intptr_t)lv_event_get_user_data(e);
    if (act == -1) {
        sd_modal_change_page(-1);
    } else if (act == 1) {
        sd_modal_change_page(1);
    } else {
        shell_ui_close_sd_files_modal();
    }
}

static lv_obj_t *make_sd_footer_btn(lv_obj_t *parent, const char *txt, int32_t w, int32_t h, intptr_t act)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_make(45, 48, 64), 0);
    lv_obj_set_style_bg_color(btn, lv_color_make(30, 32, 42), LV_STATE_DISABLED);
    lv_obj_set_style_text_opa(btn, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_set_style_border_color(btn, lv_color_make(75, 80, 102), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_radius(btn, 4, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_add_event_cb(btn, sd_modal_btn_cb, LV_EVENT_CLICKED, (void *)act);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(240, 244, 250), 0);
    lv_obj_center(lbl);
    return btn;
}

bool shell_ui_show_sd_files_modal(const ui_sd_files_opts_t *opts)
{
    if (s_sd_overlay != NULL) {
        shell_ui_close_sd_files_modal();
    }
    int32_t dw = get_disp_w();
    int32_t dh = get_disp_h();
    bool narrow = (dw < 240);

    snprintf(s_sd_title_base, sizeof(s_sd_title_base), "%s",
             (opts != NULL && opts->title != NULL && opts->title[0] != '\0') ? opts->title : "Arquivos no SD");
    snprintf(s_sd_filter, sizeof(s_sd_filter), "%s",
             (opts != NULL && opts->suffix_filter != NULL) ? opts->suffix_filter : "");
    s_sd_page = 0;
    s_sd_total = 0;
    s_sd_page_count = 1;

    lv_obj_t *overlay = lv_obj_create(lv_layer_top());
    s_sd_overlay = overlay;
    lv_obj_set_size(overlay, dw, dh);
    lv_obj_center(overlay);
    lv_obj_set_style_bg_color(overlay, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_radius(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 0, 0);
    lv_obj_set_scrollable(overlay, false);

    int32_t pw = narrow ? (dw - 12) : (dw - 16);
    int32_t ph = narrow ? (dh - 40) : (dh - 16);
    if (pw > 304) pw = 304;
    if (ph > 280) ph = 280;

    lv_obj_t *card = lv_obj_create(overlay);
    lv_obj_set_size(card, pw, ph);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_make(24, 26, 36), 0);
    lv_obj_set_style_border_color(card, lv_color_make(68, 74, 96), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 6, 0);
    lv_obj_set_style_pad_all(card, 6, 0);
    lv_obj_set_scrollable(card, false);

    s_sd_title_lbl = lv_label_create(card);
    lv_label_set_text(s_sd_title_lbl, s_sd_title_base);
    lv_obj_set_width(s_sd_title_lbl, pw - 12);
    lv_label_set_long_mode(s_sd_title_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(s_sd_title_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_sd_title_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_sd_title_lbl, lv_color_make(240, 244, 252), 0);
    lv_obj_align(s_sd_title_lbl, LV_ALIGN_TOP_MID, 0, 0);

    int32_t title_h = narrow ? 16 : 18;
    int32_t footer_h = 24;
    int32_t list_h = ph - 12 - title_h - footer_h - 8;
    if (list_h < 40) list_h = 40;

    s_sd_list = ui_flex_list_create(card);
    lv_obj_set_size(s_sd_list, pw - 12, list_h);
    lv_obj_align(s_sd_list, LV_ALIGN_TOP_MID, 0, title_h + 4);
    lv_obj_set_style_bg_color(s_sd_list, lv_color_make(16, 18, 25), 0);
    lv_obj_set_style_border_color(s_sd_list, lv_color_make(45, 48, 64), 0);
    lv_obj_set_style_border_width(s_sd_list, 1, 0);
    lv_obj_set_style_radius(s_sd_list, 4, 0);
    lv_obj_set_style_pad_all(s_sd_list, 2, 0);

    lv_obj_t *footer = lv_obj_create(card);
    lv_obj_set_size(footer, pw - 12, footer_h);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(footer, 0, 0);
    lv_obj_set_style_pad_all(footer, 0, 0);
    lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(footer, false);

    int32_t bw_nav = narrow ? 44 : 76;
    int32_t bw_cls = narrow ? 52 : 84;
    s_sd_btn_prev = make_sd_footer_btn(footer, narrow ? "<" : "< Ant.", bw_nav, 22, -1);
    s_sd_btn_close = make_sd_footer_btn(footer, "Fechar", bw_cls, 22, 0);
    s_sd_btn_next = make_sd_footer_btn(footer, narrow ? ">" : "Próx. >", bw_nav, 22, 1);

    sd_modal_populate_page();
    if (s_focus_visible) {
        set_focus_obj(s_sd_btn_close);
    }
    return true;
}

void shell_ui_close_sd_files_modal(void)
{
    if (s_sd_overlay != NULL) {
        lv_obj_t *ov = s_sd_overlay;
        s_sd_overlay = NULL;
        s_sd_title_lbl = NULL;
        s_sd_list = NULL;
        s_sd_btn_prev = NULL;
        s_sd_btn_next = NULL;
        s_sd_btn_close = NULL;
        clear_focus_obj();
        lv_obj_del(ov);
    }
}

bool shell_ui_is_sd_files_modal_open(void)
{
    return (s_sd_overlay != NULL);
}

int shell_ui_get_sd_files_modal_page(void)
{
    return s_sd_page;
}

int shell_ui_get_sd_files_modal_page_count(void)
{
    return s_sd_page_count;
}

#else
void shell_ui_init(const shell_ui_config_t *cfg) { (void)cfg; }
void shell_ui_refresh_launcher(void) {}
void shell_ui_refresh_theme(void) {}
void shell_ui_on_rotation_changed(void) {}
void shell_ui_deinit(void) {}
bool shell_ui_open_app(const char *app_id) { return app_manager_launch(app_id); }
void shell_ui_exit_app(void) { (void)app_manager_stop_active(); }
void shell_ui_goto_col(int col) { (void)col; }
void shell_ui_navigate_swipe(shell_swipe_dir_t dir) { (void)dir; }
void shell_ui_push_subscreen(shell_subscreen_t sub) { (void)sub; }
void shell_ui_pop_subscreen(void) {}
void shell_ui_handle_home_button(void) {}
int shell_ui_get_current_col(void) { return 0; }
int shell_ui_get_total_cols(void) { return 1; }
int shell_ui_get_subscreen_depth(void) { return 0; }
shell_subscreen_t shell_ui_get_top_subscreen(void) { return SHELL_SUBSCREEN_NONE; }
bool shell_ui_wants_keep_screen_on(void) { return false; }
void shell_ui_handle_hid_event(const hid_event_t *ev) { (void)ev; }
void shell_ui_handle_mouse_report(int16_t dx, int16_t dy, int8_t wheel, uint8_t buttons)
{
    (void)dx; (void)dy; (void)wheel; (void)buttons;
}
void shell_ui_set_mouse_visible(bool visible) { (void)visible; }
bool shell_ui_is_mouse_visible(void) { return false; }
void shell_ui_get_mouse_pos(int32_t *out_x, int32_t *out_y)
{
    if (out_x != NULL) *out_x = 0;
    if (out_y != NULL) *out_y = 0;
}
void shell_ui_show_passkey_popup(uint32_t passkey, const uint8_t mac[6])
{
    (void)passkey; (void)mac;
}
void shell_ui_hide_passkey_popup(void) {}
bool shell_ui_is_passkey_popup_visible(void) { return false; }
bool shell_ui_is_focus_visible(void) { return false; }
bool shell_ui_is_focused_clickable(void) { return false; }
bool shell_ui_is_slider_editing(void) { return false; }
int shell_ui_get_focus_index(void) { return -1; }
int shell_ui_get_focus_count(void) { return 0; }
bool shell_ui_show_keyboard(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data)
{
    (void)opts; (void)cb; (void)user_data;
    return false;
}
void shell_ui_close_keyboard(void) {}
bool shell_ui_is_keyboard_open(void) { return false; }
void shell_ui_handle_text_input(char ch) { (void)ch; }
int32_t shell_ui_get_subscreen_header_height(bool narrow) { return narrow ? 46 : 26; }
int32_t shell_ui_get_subscreen_body_height(void) { return 146; }
bool shell_ui_show_confirm(const ui_confirm_opts_t *opts, ui_confirm_cb_t cb, void *user_data)
{
    (void)opts; (void)cb; (void)user_data;
    return false;
}
void shell_ui_close_confirm(void) {}
bool shell_ui_is_confirm_open(void) { return false; }
bool shell_ui_show_sd_files_modal(const ui_sd_files_opts_t *opts)
{
    (void)opts;
    return false;
}
void shell_ui_close_sd_files_modal(void) {}
bool shell_ui_is_sd_files_modal_open(void) { return false; }
int shell_ui_get_sd_files_modal_page(void) { return 0; }
int shell_ui_get_sd_files_modal_page_count(void) { return 1; }
#endif
