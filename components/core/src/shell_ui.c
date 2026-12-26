#include "shell_ui.h"
#include "app_manager.h"
#include "launcher_screen.h"
#include "system_info_screen.h"
#include "settings_screen.h"
#include "ble_scan_screen.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "shell_ui";

#define SWIPE_MIN_DX      36
#define MAX_SUB_DEPTH     4
#define MAX_STRIP_COLS    (APP_MAX_PAGES + 2)

shell_swipe_dir_t shell_evaluate_swipe(int32_t start_x, int32_t start_y,
                                       int32_t end_x, int32_t end_y)
{
    int32_t dx = end_x - start_x;
    int32_t dy = end_y - start_y;
    int32_t adx = (dx < 0) ? -dx : dx;
    int32_t ady = (dy < 0) ? -dy : dy;

    if (adx < SWIPE_MIN_DX) {
        return SHELL_SWIPE_NONE;
    }
    if ((adx * 10) < (ady * 13)) {
        return SHELL_SWIPE_NONE;
    }
    return (dx < 0) ? SHELL_SWIPE_LEFT : SHELL_SWIPE_RIGHT;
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

/* Rastreamento manual de swipe no indev (sem brigar com slider/botão) */
static bool s_indev_pressed = false;
static bool s_swipe_blocked = false;
static lv_point_t s_press_start = {0, 0};
static lv_point_t s_press_last = {0, 0};
static lv_timer_t *s_swipe_poll_timer = NULL;

static void rebuild_strip(void);
static void render_top_subscreen(void);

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

static void on_launcher_open_app(const char *app_id)
{
    (void)shell_ui_open_app(app_id);
}

static void on_sys_brightness(uint8_t b)
{
    if (s_cfg.on_set_brightness != NULL) {
        s_cfg.on_set_brightness(b);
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

static void on_settings_open_ble(void)
{
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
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
    lv_obj_set_style_bg_color(parent, lv_color_make(24, 16, 18), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, 268, 128);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_make(46, 22, 26), 0);
    lv_obj_set_style_border_color(card, lv_color_make(230, 70, 50), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(card, 8, 0);
    lv_obj_add_event_cb(card, exit_warning_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *icon = lv_label_create(card);
    lv_label_set_text(icon, LV_SYMBOL_WARNING);
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(icon, lv_color_make(255, 160, 0), 0);

    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text_fmt(title, "Sair de %s?", app != NULL ? app->name : "App");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_make(255, 255, 255), 0);

    lv_obj_t *desc = lv_label_create(card);
    lv_label_set_text(desc, "Toque aqui para voltar ao Launcher");
    lv_obj_set_style_text_font(desc, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(desc, lv_color_make(235, 210, 210), 0);

    lv_obj_t *hint = lv_label_create(card);
    lv_label_set_text(hint, "Deslize <- para retornar sem pausar");
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(hint, lv_color_make(190, 170, 175), 0);
}

static void clear_sub_overlay(void)
{
    if (s_sub_depth > 0) {
        shell_subscreen_t cur = s_sub_stack[s_sub_depth - 1];
        if (cur == SHELL_SUBSCREEN_SETTINGS) {
            settings_screen_deinit();
        } else if (cur == SHELL_SUBSCREEN_BLE_SCAN) {
            ble_scan_screen_deinit();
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

static void back_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        shell_ui_pop_subscreen();
    }
}

static void render_top_subscreen(void)
{
    if (s_sub_overlay != NULL) {
        lv_obj_delete(s_sub_overlay);
        s_sub_overlay = NULL;
    }
    if (s_sub_depth <= 0 || s_root == NULL) {
        return;
    }

    shell_subscreen_t top = s_sub_stack[s_sub_depth - 1];
    const app_desc_t *active = app_manager_get_active();

    s_sub_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_sub_overlay, 320, 172);
    lv_obj_align(s_sub_overlay, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_sub_overlay, lv_color_make(18, 18, 24), 0);
    lv_obj_set_style_bg_opa(s_sub_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_sub_overlay, 0, 0);
    lv_obj_set_style_radius(s_sub_overlay, 0, 0);
    lv_obj_set_style_pad_all(s_sub_overlay, 0, 0);
    lv_obj_set_scrollable(s_sub_overlay, false);

    /* Barra de título com botão < Voltar */
    lv_obj_t *bar = lv_obj_create(s_sub_overlay);
    lv_obj_set_size(bar, 320, 30);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(bar, lv_color_make(30, 32, 44), 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, 6, 0);
    lv_obj_set_style_pad_ver(bar, 0, 0);
    lv_obj_set_scrollable(bar, false);

    lv_obj_t *back = lv_button_create(bar);
    lv_obj_set_size(back, 68, 22);
    lv_obj_align(back, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_bg_color(back, lv_color_make(45, 48, 64), 0);
    lv_obj_set_style_border_width(back, 0, 0);
    lv_obj_set_style_radius(back, 6, 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_set_ext_click_area(back, 10);
    lv_obj_add_event_cb(back, back_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT " Voltar");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_10, 0);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(bar);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(title, lv_color_make(255, 255, 255), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 24, 0);

    lv_obj_t *body = lv_obj_create(s_sub_overlay);
    lv_obj_set_size(body, 320, 142);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_scrollable(body, false);

    if (top == SHELL_SUBSCREEN_SETTINGS) {
        lv_label_set_text(title, "Configuracoes");
        settings_screen_callbacks_t scbs = {
            .get_rotation = s_cfg.get_rotation,
            .on_toggle_rotation = s_cfg.on_toggle_rotation,
            .on_open_ble_scan = on_settings_open_ble,
        };
        settings_screen_init(body, &scbs);
    } else if (top == SHELL_SUBSCREEN_BLE_SCAN) {
        lv_label_set_text(title, "Sincronizar BLE");
        ble_scan_screen_init(body);
    } else if (top == SHELL_SUBSCREEN_APP_SETTINGS) {
        char buf[48];
        snprintf(buf, sizeof(buf), "Config. %s", active != NULL ? active->name : "App");
        lv_label_set_text(title, buf);
        if (active != NULL && active->on_open_settings != NULL) {
            active->on_open_settings(body);
        }
    }
}

static void destroy_current_strip(void)
{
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
    if (s_root == NULL) {
        return;
    }
    destroy_current_strip();

    const app_desc_t *active = app_manager_get_active();

    s_tileview = lv_tileview_create(s_root);
    lv_obj_set_size(s_tileview, 320, 172);
    lv_obj_align(s_tileview, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_tileview, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_pad_all(s_tileview, 0, 0);
    lv_obj_set_style_border_width(s_tileview, 0, 0);
    lv_obj_set_scrollbar_mode(s_tileview, LV_SCROLLBAR_MODE_OFF);
    /* Navegação horizontal controlada exclusivamente pelo detector de swipe (zero tearing) */
    lv_obj_set_scrollable(s_tileview, false);

    system_info_callbacks_t sys_cbs = {
        .active_app_name = (active != NULL) ? active->name : NULL,
        .has_app_settings = (active != NULL && active->on_open_settings != NULL),
        .has_active_app = (active != NULL),
        .initial_brightness = (s_cfg.get_brightness != NULL) ? s_cfg.get_brightness() : 60U,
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
            launcher_screen_create_page(s_tiles[i], i, k, on_launcher_open_app);
        }

        s_tiles[k] = lv_tileview_add_tile(s_tileview, (uint8_t)k, 0, LV_DIR_NONE);
        system_info_screen_init(s_tiles[k], &sys_cbs);

        s_current_col = 0;
        lv_obj_set_tile_id(s_tileview, 0, 0, LV_ANIM_OFF);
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

        /* Abre sempre na página 1 do app (Col 1) */
        s_current_col = 1;
        lv_obj_set_tile_id(s_tileview, 1, 0, LV_ANIM_OFF);
    }
}

static void swipe_poll_timer_cb(lv_timer_t *t)
{
    (void)t;
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev != NULL) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            break;
        }
        indev = lv_indev_get_next(indev);
    }
    if (indev == NULL) {
        return;
    }

    lv_indev_state_t st = lv_indev_get_state(indev);
    lv_point_t pt = {0, 0};
    lv_indev_get_point(indev, &pt);

    if (st == LV_INDEV_STATE_PRESSED) {
        if (s_cfg.on_user_activity != NULL) {
            s_cfg.on_user_activity();
        }
        if (!s_indev_pressed) {
            s_indev_pressed = true;
            s_press_start = pt;
            s_press_last = pt;
            lv_obj_t *hit = lv_indev_get_active_obj();
            s_swipe_blocked = is_obj_or_ancestor_slider(hit);
        } else {
            s_press_last = pt;
        }
    } else if (s_indev_pressed) {
        s_indev_pressed = false;
        if (!s_swipe_blocked) {
            shell_swipe_dir_t dir = shell_evaluate_swipe(
                s_press_start.x, s_press_start.y, s_press_last.x, s_press_last.y);
            if (dir != SHELL_SWIPE_NONE) {
                shell_ui_navigate_swipe(dir);
            }
        }
        s_swipe_blocked = false;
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
    rebuild_strip();
}

static void hook_activity(void)
{
    if (s_cfg.on_user_activity != NULL) {
        s_cfg.on_user_activity();
    }
}

void shell_ui_init(const shell_ui_config_t *cfg)
{
    if (cfg != NULL) {
        s_cfg = *cfg;
    } else {
        memset(&s_cfg, 0, sizeof(s_cfg));
    }

    app_manager_hooks_t hooks = {
        .on_app_started = hook_app_started,
        .on_app_stopped = hook_app_stopped,
        .on_activity = hook_activity,
    };
    app_manager_init(&hooks);

    s_root = lv_screen_active();
    lv_obj_clean(s_root);
    lv_obj_set_style_bg_color(s_root, lv_color_make(18, 18, 24), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_root, false);

    s_sub_depth = 0;
    s_sub_overlay = NULL;
    rebuild_strip();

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

void shell_ui_deinit(void)
{
    if (s_swipe_poll_timer != NULL) {
        lv_timer_del(s_swipe_poll_timer);
        s_swipe_poll_timer = NULL;
    }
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
    if (sub == SHELL_SUBSCREEN_NONE || s_sub_depth >= MAX_SUB_DEPTH) {
        return;
    }
    /* Desativa tela anterior sem remover da pilha */
    if (s_sub_depth > 0) {
        shell_subscreen_t prev = s_sub_stack[s_sub_depth - 1];
        if (prev == SHELL_SUBSCREEN_SETTINGS) settings_screen_deinit();
        else if (prev == SHELL_SUBSCREEN_BLE_SCAN) ble_scan_screen_deinit();
    }
    s_sub_stack[s_sub_depth++] = sub;
    render_top_subscreen();
}

void shell_ui_pop_subscreen(void)
{
    if (s_sub_depth <= 0) {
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

#else
void shell_ui_init(const shell_ui_config_t *cfg) { (void)cfg; }
void shell_ui_refresh_launcher(void) {}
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
#endif
