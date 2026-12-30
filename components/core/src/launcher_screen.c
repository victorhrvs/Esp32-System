#include "launcher_screen.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_status_bar.h"
#include "app_manager.h"
#include "system_hal.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_TESTING

#define MAX_LAUNCHER_PAGES 4

typedef struct {
    ui_status_bar_t status_bar;
    lv_obj_t *hero_clock;
} launcher_page_refs_t;

static launcher_open_app_cb_t s_on_open_app = NULL;
static launcher_open_settings_cb_t s_on_open_settings = NULL;
static lv_timer_t *s_status_timer = NULL;
static launcher_page_refs_t s_pages[MAX_LAUNCHER_PAGES];
static int s_page_count = 0;

static const app_desc_t k_settings_card = {
    .id = NULL,
    .name = "Configurações",
    .subtitle = "Sistema",
    .icon_symbol = LV_SYMBOL_SETTINGS,
    .accent_color_hex = 0x3A7BFF,
};

static void set_label_dirty(lv_obj_t *lbl, const char *text)
{
    if (lbl == NULL || text == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(lbl);
    if (cur == NULL || strcmp(cur, text) != 0) {
        lv_label_set_text(lbl, text);
    }
}

static lv_color_t blend_accent(uint32_t hex, uint8_t br, uint8_t bg, uint8_t bb, uint8_t pct)
{
    uint8_t ar = (uint8_t)((hex >> 16) & 0xFFU);
    uint8_t ag = (uint8_t)((hex >> 8) & 0xFFU);
    uint8_t ab = (uint8_t)(hex & 0xFFU);
    uint8_t r = (uint8_t)(((uint32_t)br * (100U - pct) + (uint32_t)ar * pct) / 100U);
    uint8_t g = (uint8_t)(((uint32_t)bg * (100U - pct) + (uint32_t)ag * pct) / 100U);
    uint8_t b = (uint8_t)(((uint32_t)bb * (100U - pct) + (uint32_t)ab * pct) / 100U);
    return lv_color_make(r, g, b);
}

static void apply_card_style(lv_obj_t *card, uint32_t accent_hex, int32_t radius)
{
    const ui_theme_t *th = ui_theme_get_active();
    lv_color_t top_col;
    lv_color_t bot_col;
    lv_color_t brd_col;
    lv_color_t press_top;
    lv_color_t press_brd;

    if (th->launcher_use_app_accents) {
        top_col = blend_accent(accent_hex, 21, 24, 34, 18);
        bot_col = lv_color_make(19, 22, 31);
        brd_col = blend_accent(accent_hex, 21, 24, 34, 46);
        press_top = blend_accent(accent_hex, 21, 24, 34, 34);
        press_brd = blend_accent(accent_hex, 21, 24, 34, 82);
    } else {
        top_col = lv_color_hex(th->card_top);
        bot_col = lv_color_hex(th->card_bottom);
        brd_col = lv_color_hex(th->card_border);
        press_top = lv_color_hex(th->card_pressed_top);
        press_brd = lv_color_hex(th->card_pressed_border);
    }

    lv_obj_set_style_radius(card, radius, 0);
    lv_obj_set_style_bg_color(card, top_col, 0);
    lv_obj_set_style_bg_grad_color(card, bot_col, 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, brd_col, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);

    lv_obj_set_style_bg_color(card, press_top, LV_STATE_PRESSED);
    lv_obj_set_style_bg_grad_color(card, th->launcher_use_app_accents ? top_col : bot_col, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(card, press_brd, LV_STATE_PRESSED);
}

static lv_obj_t *create_squircle_badge(lv_obj_t *parent,
                                       uint32_t accent_hex,
                                       int32_t size,
                                       int32_t radius,
                                       const char *symbol)
{
    uint8_t ar = (uint8_t)((accent_hex >> 16) & 0xFFU);
    uint8_t ag = (uint8_t)((accent_hex >> 8) & 0xFFU);
    uint8_t ab = (uint8_t)(accent_hex & 0xFFU);
    lv_color_t top_col = blend_accent(0xFFFFFF, ar, ag, ab, 18);

    lv_obj_t *badge = lv_obj_create(parent);
    lv_obj_set_size(badge, size, size);
    lv_obj_set_style_radius(badge, radius, 0);
    lv_obj_set_style_bg_color(badge, top_col, 0);
    lv_obj_set_style_bg_grad_color(badge, lv_color_hex(accent_hex), 0);
    lv_obj_set_style_bg_grad_dir(badge, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(badge, 0, 0);
    lv_obj_set_style_pad_all(badge, 0, 0);
    lv_obj_set_scrollable(badge, false);
    lv_obj_set_clickable(badge, false);

    lv_obj_t *icon = lv_label_create(badge);
    lv_label_set_text(icon, symbol != NULL ? symbol : LV_SYMBOL_PLAY);
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(icon, lv_color_make(255, 255, 255), 0);
    lv_obj_center(icon);
    return badge;
}

static void update_status_cb(lv_timer_t *t)
{
    (void)t;

    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    char clk_buf[16];
    if (lt != NULL) {
        snprintf(clk_buf, sizeof(clk_buf), "%02d:%02d", lt->tm_hour, lt->tm_min);
    } else {
        snprintf(clk_buf, sizeof(clk_buf), "--:--");
    }

    system_hal_info_t info;
    const system_hal_info_t *info_ptr = system_hal_get_info(&info) ? &info : NULL;

    for (int i = 0; i < s_page_count; i++) {
        launcher_page_refs_t *p = &s_pages[i];
        ui_status_bar_update(&p->status_bar, info_ptr);
        set_label_dirty(p->hero_clock, clk_buf);
    }
}

static void card_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    const char *app_id = (const char *)lv_event_get_user_data(e);
    if (s_on_open_app != NULL && app_id != NULL) {
        s_on_open_app(app_id);
    }
}

static void settings_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_on_open_settings != NULL) {
        s_on_open_settings();
    }
}

static bool get_launcher_slot_item(int linear_idx,
                                   int total_apps,
                                   int per_page,
                                   bool *is_settings_out,
                                   const app_desc_t **app_out)
{
    int target = per_page - 1;
    if (target < 0) {
        target = 0;
    }
    int settings_slot = (total_apps < target) ? total_apps : target;
    int total_items = total_apps + 1;
    if (linear_idx < 0 || linear_idx >= total_items) {
        return false;
    }
    if (linear_idx == settings_slot) {
        if (is_settings_out != NULL) *is_settings_out = true;
        if (app_out != NULL) *app_out = &k_settings_card;
        return true;
    }
    int app_idx = (linear_idx < settings_slot) ? linear_idx : (linear_idx - 1);
    const app_desc_t *app = app_manager_get_at(app_idx);
    if (app == NULL) {
        return false;
    }
    if (is_settings_out != NULL) *is_settings_out = false;
    if (app_out != NULL) *app_out = app;
    return true;
}

static void create_featured_card(lv_obj_t *parent,
                                 const app_desc_t *app,
                                 bool is_settings,
                                 int32_t w,
                                 int32_t h)
{
    const ui_theme_t *th = ui_theme_get_active();
    uint32_t accent = app->accent_color_hex ? app->accent_color_hex : 0x0A84FF;
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, w, h);
    apply_card_style(card, accent, 14);
    lv_obj_set_style_pad_hor(card, th->launcher_show_icon_badge ? 8 : 12, 0);
    lv_obj_set_style_pad_ver(card, 6, 0);
    lv_obj_set_style_pad_column(card, th->launcher_show_icon_badge ? 8 : 12, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(card, false);
    if (is_settings) {
        lv_obj_add_event_cb(card, settings_click_cb, LV_EVENT_CLICKED, NULL);
    } else {
        lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)app->id);
    }

    if (th->launcher_show_icon_badge) {
        (void)create_squircle_badge(card, accent, 36, 10, app->icon_symbol);
    } else {
        lv_obj_t *icon = lv_label_create(card);
        lv_label_set_text(icon, app->icon_symbol != NULL ? app->icon_symbol : LV_SYMBOL_PLAY);
        lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(th->icon_color), 0);
    }

    lv_obj_t *col = lv_obj_create(card);
    lv_obj_set_size(col, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 0, 0);
    lv_obj_set_style_pad_row(col, 2, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(col, false);
    lv_obj_set_clickable(col, false);

    lv_obj_t *name_lbl = lv_label_create(col);
    lv_label_set_text(name_lbl, app->name);
    lv_obj_set_width(name_lbl, LV_PCT(100));
    lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(name_lbl, &ui_font_12, 0);
    lv_obj_set_style_text_color(name_lbl, lv_color_hex(th->text_primary), 0);

    if (app->subtitle != NULL && app->subtitle[0] != '\0') {
        lv_obj_t *sub_lbl = lv_label_create(col);
        lv_label_set_text(sub_lbl, app->subtitle);
        lv_obj_set_width(sub_lbl, LV_PCT(100));
        lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_font(sub_lbl, &ui_font_10, 0);
        lv_obj_set_style_text_color(sub_lbl, lv_color_hex(th->text_secondary), 0);
    }

    lv_obj_t *chev = lv_label_create(card);
    lv_label_set_text(chev, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_font(chev, &ui_font_10, 0);
    lv_obj_set_style_text_color(chev, lv_color_hex(th->text_muted), 0);
}

static void create_vertical_card(lv_obj_t *parent,
                                 const app_desc_t *app,
                                 bool is_settings,
                                 int32_t w,
                                 int32_t h,
                                 int32_t badge_sz,
                                 int32_t radius)
{
    const ui_theme_t *th = ui_theme_get_active();
    uint32_t accent = app->accent_color_hex ? app->accent_color_hex : 0x0A84FF;
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, w, h);
    apply_card_style(card, accent, radius);
    lv_obj_set_style_pad_all(card, 5, 0);
    lv_obj_set_style_pad_row(card, th->launcher_show_icon_badge ? 6 : 8, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(card, false);
    if (is_settings) {
        lv_obj_add_event_cb(card, settings_click_cb, LV_EVENT_CLICKED, NULL);
    } else {
        lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)app->id);
    }

    if (th->launcher_show_icon_badge) {
        (void)create_squircle_badge(card, accent, badge_sz, 11, app->icon_symbol);
    } else {
        /* Versao ultra-leve: icone direto sobre o card (-1 lv_obj por card) */
        lv_obj_t *icon = lv_label_create(card);
        lv_label_set_text(icon, app->icon_symbol != NULL ? app->icon_symbol : LV_SYMBOL_PLAY);
        lv_obj_set_style_text_font(icon, (w >= 88) ? &lv_font_montserrat_24 : &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(th->icon_color), 0);
    }

    lv_obj_t *text_box = lv_obj_create(card);
    lv_obj_set_size(text_box, w - 10, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(text_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(text_box, 0, 0);
    lv_obj_set_style_pad_all(text_box, 0, 0);
    lv_obj_set_style_pad_row(text_box, 1, 0);
    lv_obj_set_flex_flow(text_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(text_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(text_box, false);
    lv_obj_set_clickable(text_box, false);

    lv_obj_t *name_lbl = lv_label_create(text_box);
    lv_label_set_text(name_lbl, app->name);
    lv_obj_set_width(name_lbl, w - 10);
    lv_obj_set_style_text_align(name_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(name_lbl, is_settings ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(name_lbl, lv_color_hex(th->text_primary), 0);

    if (app->subtitle != NULL && app->subtitle[0] != '\0') {
        lv_obj_t *sub_lbl = lv_label_create(text_box);
        lv_label_set_text(sub_lbl, app->subtitle);
        lv_obj_set_width(sub_lbl, w - 10);
        lv_obj_set_style_text_align(sub_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_font(sub_lbl, &ui_font_10, 0);
        lv_obj_set_style_text_color(sub_lbl, lv_color_hex(th->text_secondary), 0);
    }
}

int launcher_screen_get_cards_per_page(void)
{
    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    return (dw > 0 && dw < 240) ? 4 : LAUNCHER_CARDS_PER_PAGE;
}

int launcher_screen_get_page_count(void)
{
    int total_items = app_manager_get_count() + 1; /* apps + card Configuracoes */
    int per_page = launcher_screen_get_cards_per_page();
    return (total_items + per_page - 1) / per_page;
}

void launcher_screen_create_page(lv_obj_t *parent,
                                 int page_index,
                                 int total_pages,
                                 launcher_open_app_cb_t on_open_app,
                                 launcher_open_settings_cb_t on_open_settings)
{
    if (parent == NULL) {
        return;
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    bool narrow = (dw < 240);
    int per_page = launcher_screen_get_cards_per_page();

    s_on_open_app = on_open_app;
    s_on_open_settings = on_open_settings;

    launcher_page_refs_t *refs = NULL;
    if (s_page_count < MAX_LAUNCHER_PAGES) {
        refs = &s_pages[s_page_count++];
        memset(refs, 0, sizeof(*refs));
    }

    const ui_theme_t *th = ui_theme_get_active();
    /* Fundo do tema ativo */
    lv_obj_set_style_bg_color(parent, lv_color_hex(th->bg_screen), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    ui_status_bar_t local_sb;
    ui_status_bar_t *sb_ptr = (refs != NULL) ? &refs->status_bar : &local_sb;
    ui_status_bar_create(sb_ptr,
                         parent,
                         narrow ? UI_STATUS_BAR_LAUNCHER_V : UI_STATUS_BAR_LAUNCHER_H,
                         NULL);

    if (narrow) {
        /* Hero Clock centralizado sem engrenagem (172x42) */
        lv_obj_t *hero = lv_obj_create(parent);
        lv_obj_set_size(hero, dw, 42);
        lv_obj_align(hero, LV_ALIGN_TOP_MID, 0, 26);
        lv_obj_set_style_bg_opa(hero, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(hero, 0, 0);
        lv_obj_set_style_pad_all(hero, 0, 0);
        lv_obj_set_scrollable(hero, false);
        lv_obj_set_clickable(hero, false);

        lv_obj_t *clock_lbl = lv_label_create(hero);
        lv_label_set_text(clock_lbl, "--:--");
        lv_obj_set_style_text_font(clock_lbl, &lv_font_montserrat_24, 0);
        lv_obj_set_style_text_color(clock_lbl, lv_color_hex(th->text_primary), 0);
        lv_obj_align(clock_lbl, LV_ALIGN_CENTER, 0, 0);
        if (refs != NULL) {
            refs->hero_clock = clock_lbl;
        }
    }

    /* Area de cards (Bento 1+2 / 2x2 vertical ou 3x1 horizontal) */
    lv_obj_t *grid = lv_obj_create(parent);
    if (narrow) {
        lv_obj_set_size(grid, dw, dh - 94);
        lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 72);
        lv_obj_set_style_pad_hor(grid, 8, 0);
        lv_obj_set_style_pad_ver(grid, 4, 0);
        lv_obj_set_style_pad_column(grid, 8, 0);
        lv_obj_set_style_pad_row(grid, 8, 0);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    } else {
        lv_obj_set_size(grid, dw, 120);
        lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 30);
        lv_obj_set_style_pad_hor(grid, 10, 0);
        lv_obj_set_style_pad_ver(grid, 6, 0);
        lv_obj_set_style_pad_column(grid, 8, 0);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_scrollable(grid, false);

    int start_idx = page_index * per_page;
    int total_apps = app_manager_get_count();
    int total_items = total_apps + 1;
    int page_items = total_items - start_idx;
    if (page_items < 0) page_items = 0;
    if (page_items > per_page) page_items = per_page;

    if (narrow) {
        for (int slot = 0; slot < page_items; slot++) {
            bool is_settings = false;
            const app_desc_t *item = NULL;
            if (!get_launcher_slot_item(start_idx + slot, total_apps, per_page, &is_settings, &item)) {
                continue;
            }
            if (page_items == 3) {
                if (slot == 0) {
                    create_featured_card(grid, item, is_settings, 156, 82);
                } else {
                    create_vertical_card(grid, item, is_settings, 74, 116, 40, 14);
                }
            } else if (page_items <= 2) {
                create_featured_card(grid, item, is_settings, 156, 84);
            } else {
                create_vertical_card(grid, item, is_settings, 74, 98, 36, 13);
            }
        }
    } else {
        for (int slot = 0; slot < page_items; slot++) {
            bool is_settings = false;
            const app_desc_t *item = NULL;
            if (!get_launcher_slot_item(start_idx + slot, total_apps, per_page, &is_settings, &item)) {
                continue;
            }
            create_vertical_card(grid, item, is_settings, 94, 104, 42, 13);
        }
    }

    /* Dots de paginacao na base (inclui System Info como ultimo ponto) */
    int dots_total = total_pages + 1;
    lv_obj_t *dots = lv_obj_create(parent);
    lv_obj_set_size(dots, LV_SIZE_CONTENT, 12);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, narrow ? -8 : -6);
    lv_obj_set_style_bg_opa(dots, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(dots, 0, 0);
    lv_obj_set_style_pad_all(dots, 0, 0);
    lv_obj_set_style_pad_column(dots, 6, 0);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(dots, false);

    for (int i = 0; i < dots_total; i++) {
        lv_obj_t *d = lv_obj_create(dots);
        bool active = (i == page_index);
        lv_obj_set_size(d, active ? 18 : 6, 6);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(active ? th->dot_active : th->dot_inactive), 0);
        lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_pad_all(d, 0, 0);
        lv_obj_set_scrollable(d, false);
    }

    update_status_cb(NULL);
    if (s_status_timer == NULL) {
        s_status_timer = lv_timer_create(update_status_cb, 1000, NULL);
    }
}

void launcher_screen_refresh_status(void)
{
    update_status_cb(NULL);
}

void launcher_screen_deinit(void)
{
    if (s_status_timer != NULL) {
        lv_timer_del(s_status_timer);
        s_status_timer = NULL;
    }
    memset(s_pages, 0, sizeof(s_pages));
    s_page_count = 0;
}

#else
int launcher_screen_get_cards_per_page(void) { return LAUNCHER_CARDS_PER_PAGE; }
int launcher_screen_get_page_count(void) { return 1; }
void launcher_screen_create_page(lv_obj_t *parent,
                                 int page_index,
                                 int total_pages,
                                 launcher_open_app_cb_t on_open_app,
                                 launcher_open_settings_cb_t on_open_settings)
{
    (void)parent; (void)page_index; (void)total_pages;
    (void)on_open_app; (void)on_open_settings;
}
void launcher_screen_refresh_status(void) {}
void launcher_screen_deinit(void) {}
#endif
