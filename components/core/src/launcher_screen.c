#include "launcher_screen.h"
#include "app_manager.h"
#include "system_hal.h"
#include "phone_sync.h"
#include "ble_service.h"
#include "wifi_service.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_TESTING

#define MAX_LAUNCHER_PAGES 4

typedef struct {
    lv_obj_t *clock;
    lv_obj_t *date;
    lv_obj_t *gps;
    lv_obj_t *bt;
    lv_obj_t *wifi;
    lv_obj_t *bat_pill;
    lv_obj_t *bat_fill;
    lv_obj_t *bat_lbl;
} launcher_page_refs_t;

static launcher_open_app_cb_t s_on_open_app = NULL;
static launcher_open_settings_cb_t s_on_open_settings = NULL;
static lv_timer_t *s_status_timer = NULL;
static launcher_page_refs_t s_pages[MAX_LAUNCHER_PAGES];
static int s_page_count = 0;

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
    lv_color_t top_col = blend_accent(accent_hex, 21, 24, 34, 18);
    lv_color_t bot_col = lv_color_make(19, 22, 31);
    lv_color_t brd_col = blend_accent(accent_hex, 21, 24, 34, 46);
    lv_color_t press_top = blend_accent(accent_hex, 21, 24, 34, 34);
    lv_color_t press_brd = blend_accent(accent_hex, 21, 24, 34, 82);

    lv_obj_set_style_radius(card, radius, 0);
    lv_obj_set_style_bg_color(card, top_col, 0);
    lv_obj_set_style_bg_grad_color(card, bot_col, 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, brd_col, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);

    lv_obj_set_style_bg_color(card, press_top, LV_STATE_PRESSED);
    lv_obj_set_style_bg_grad_color(card, top_col, LV_STATE_PRESSED);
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

static int battery_voltage_to_pct(float v)
{
    float pct = (v - 3.30f) / (4.20f - 3.30f) * 100.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return (int)(pct + 0.5f);
}

static void update_status_cb(lv_timer_t *t)
{
    (void)t;
    static const char *k_wdays[7] = { "DOM", "SEG", "TER", "QUA", "QUI", "SEX", "SAB" };

    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    char clk_buf[16];
    char date_buf[16];
    if (lt != NULL) {
        snprintf(clk_buf, sizeof(clk_buf), "%02d:%02d", lt->tm_hour, lt->tm_min);
        int wd = (lt->tm_wday >= 0 && lt->tm_wday < 7) ? lt->tm_wday : 0;
        snprintf(date_buf, sizeof(date_buf), "%s %02d", k_wdays[wd], lt->tm_mday);
    } else {
        snprintf(clk_buf, sizeof(clk_buf), "--:--");
        snprintf(date_buf, sizeof(date_buf), "-- --");
    }

    phone_gps_status_t gst = phone_sync_get_gps_status_now();
    bool bt_on = ble_service_is_active();
    bool wifi_on = wifi_service_is_active();

    system_hal_info_t info;
    bool has_info = system_hal_get_info(&info);
    bool has_bat = has_info && info.has_battery;
    int bat_pct = has_bat ? battery_voltage_to_pct(info.battery_voltage_v) : 0;
    char bat_buf[12];
    snprintf(bat_buf, sizeof(bat_buf), "%d%%", bat_pct);
    int32_t fill_w = (bat_pct * 8) / 100;
    if (fill_w < 2) fill_w = 2;
    if (fill_w > 8) fill_w = 8;
    lv_color_t bat_col = (bat_pct >= 50)
                             ? lv_color_make(0, 184, 101)
                             : ((bat_pct >= 20) ? lv_color_make(255, 180, 0) : lv_color_make(230, 50, 50));

    for (int i = 0; i < s_page_count; i++) {
        launcher_page_refs_t *p = &s_pages[i];
        set_label_dirty(p->clock, clk_buf);
        set_label_dirty(p->date, date_buf);

        if (p->gps != NULL) {
            if (gst == PHONE_GPS_VALID) {
                lv_obj_set_style_text_color(p->gps, lv_color_make(0, 184, 101), 0);
                lv_obj_set_style_text_opa(p->gps, LV_OPA_COVER, 0);
            } else if (gst == PHONE_GPS_CONNECTED_NO_FIX) {
                lv_obj_set_style_text_color(p->gps, lv_color_make(240, 244, 255), 0);
                lv_obj_set_style_text_opa(p->gps, LV_OPA_COVER, 0);
            } else {
                lv_obj_set_style_text_color(p->gps, lv_color_make(255, 255, 255), 0);
                lv_obj_set_style_text_opa(p->gps, LV_OPA_30, 0);
            }
        }
        if (p->bt != NULL) {
            lv_obj_set_style_text_color(p->bt,
                                        bt_on ? lv_color_make(10, 132, 255) : lv_color_make(255, 255, 255),
                                        0);
            lv_obj_set_style_text_opa(p->bt, bt_on ? LV_OPA_COVER : LV_OPA_30, 0);
        }
        if (p->wifi != NULL) {
            lv_obj_set_style_text_color(p->wifi, lv_color_make(240, 244, 255), 0);
            lv_obj_set_style_text_opa(p->wifi, wifi_on ? LV_OPA_COVER : LV_OPA_30, 0);
        }
        if (p->bat_pill != NULL) {
            lv_obj_set_hidden(p->bat_pill, !has_bat);
            if (has_bat) {
                set_label_dirty(p->bat_lbl, bat_buf);
                if (p->bat_fill != NULL) {
                    lv_obj_set_width(p->bat_fill, fill_w);
                    lv_obj_set_style_bg_color(p->bat_fill, bat_col, 0);
                }
            }
        }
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

static void create_status_icons(lv_obj_t *parent, launcher_page_refs_t *refs, int32_t gap)
{
    lv_obj_t *grp = lv_obj_create(parent);
    lv_obj_set_size(grp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(grp, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grp, 0, 0);
    lv_obj_set_style_pad_all(grp, 0, 0);
    lv_obj_set_style_pad_column(grp, gap, 0);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(grp, false);
    lv_obj_align(grp, LV_ALIGN_RIGHT_MID, 0, 0);

    lv_obj_t *gps = lv_label_create(grp);
    lv_label_set_text(gps, LV_SYMBOL_GPS);
    lv_obj_set_style_text_font(gps, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(gps, lv_color_make(255, 255, 255), 0);
    lv_obj_set_style_text_opa(gps, LV_OPA_30, 0);

    lv_obj_t *bt = lv_label_create(grp);
    lv_label_set_text(bt, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_font(bt, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(bt, lv_color_make(255, 255, 255), 0);
    lv_obj_set_style_text_opa(bt, LV_OPA_30, 0);

    lv_obj_t *wifi = lv_label_create(grp);
    lv_label_set_text(wifi, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(wifi, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(wifi, lv_color_make(255, 255, 255), 0);
    lv_obj_set_style_text_opa(wifi, LV_OPA_30, 0);

    lv_obj_t *bat_pill = lv_obj_create(grp);
    lv_obj_set_size(bat_pill, LV_SIZE_CONTENT, 14);
    lv_obj_set_style_bg_color(bat_pill, lv_color_make(22, 26, 36), 0);
    lv_obj_set_style_bg_opa(bat_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(bat_pill, lv_color_make(46, 52, 68), 0);
    lv_obj_set_style_border_width(bat_pill, 1, 0);
    lv_obj_set_style_radius(bat_pill, 4, 0);
    lv_obj_set_style_pad_hor(bat_pill, 3, 0);
    lv_obj_set_style_pad_ver(bat_pill, 0, 0);
    lv_obj_set_style_pad_column(bat_pill, 3, 0);
    lv_obj_set_flex_flow(bat_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bat_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bat_pill, false);

    lv_obj_t *bat_box = lv_obj_create(bat_pill);
    lv_obj_set_size(bat_box, 12, 7);
    lv_obj_set_style_bg_opa(bat_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(bat_box, lv_color_make(120, 130, 150), 0);
    lv_obj_set_style_border_width(bat_box, 1, 0);
    lv_obj_set_style_radius(bat_box, 2, 0);
    lv_obj_set_style_pad_all(bat_box, 1, 0);
    lv_obj_set_scrollable(bat_box, false);

    lv_obj_t *bat_fill = lv_obj_create(bat_box);
    lv_obj_set_size(bat_fill, 6, 3);
    lv_obj_align(bat_fill, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_bg_color(bat_fill, lv_color_make(0, 184, 101), 0);
    lv_obj_set_style_bg_opa(bat_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bat_fill, 0, 0);
    lv_obj_set_style_radius(bat_fill, 1, 0);
    lv_obj_set_scrollable(bat_fill, false);

    lv_obj_t *bat_lbl = lv_label_create(bat_pill);
    lv_label_set_text(bat_lbl, "--%");
    lv_obj_set_style_text_font(bat_lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(bat_lbl, lv_color_make(220, 226, 240), 0);

    if (refs != NULL) {
        refs->gps = gps;
        refs->bt = bt;
        refs->wifi = wifi;
        refs->bat_pill = bat_pill;
        refs->bat_fill = bat_fill;
        refs->bat_lbl = bat_lbl;
    }
}

static lv_obj_t *create_settings_pill(lv_obj_t *parent, int32_t w, int32_t h, const lv_font_t *font, int32_t ext)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btn, lv_color_make(22, 25, 34), 0);
    lv_obj_set_style_bg_color(btn, lv_color_make(36, 42, 58), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, lv_color_make(48, 54, 70), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_ext_click_area(btn, ext);
    lv_obj_add_event_cb(btn, settings_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ico = lv_label_create(btn);
    lv_label_set_text(ico, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(ico, font, 0);
    lv_obj_set_style_text_color(ico, lv_color_make(175, 185, 208), 0);
    lv_obj_center(ico);
    return btn;
}

static void create_featured_card(lv_obj_t *parent, const app_desc_t *app, int32_t w, int32_t h)
{
    uint32_t accent = app->accent_color_hex ? app->accent_color_hex : 0x0A84FF;
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, w, h);
    apply_card_style(card, accent, 14);
    lv_obj_set_style_pad_hor(card, 8, 0);
    lv_obj_set_style_pad_ver(card, 6, 0);
    lv_obj_set_style_pad_column(card, 8, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(card, false);
    lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)app->id);

    (void)create_squircle_badge(card, accent, 36, 10, app->icon_symbol);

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
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(name_lbl, lv_color_make(248, 250, 255), 0);

    if (app->subtitle != NULL && app->subtitle[0] != '\0') {
        lv_obj_t *sub_lbl = lv_label_create(col);
        lv_label_set_text(sub_lbl, app->subtitle);
        lv_obj_set_width(sub_lbl, LV_PCT(100));
        lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_font(sub_lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(sub_lbl, lv_color_make(145, 155, 175), 0);
    }

    lv_obj_t *chev = lv_label_create(card);
    lv_label_set_text(chev, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_font(chev, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(chev, lv_color_make(115, 125, 145), 0);
}

static void create_vertical_card(lv_obj_t *parent,
                                 const app_desc_t *app,
                                 int32_t w,
                                 int32_t h,
                                 int32_t badge_sz,
                                 int32_t radius)
{
    uint32_t accent = app->accent_color_hex ? app->accent_color_hex : 0x0A84FF;
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, w, h);
    apply_card_style(card, accent, radius);
    lv_obj_set_style_pad_all(card, 5, 0);
    lv_obj_set_style_pad_row(card, 6, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(card, false);
    lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)app->id);

    (void)create_squircle_badge(card, accent, badge_sz, 11, app->icon_symbol);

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
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(name_lbl, lv_color_make(248, 250, 255), 0);

    if (app->subtitle != NULL && app->subtitle[0] != '\0') {
        lv_obj_t *sub_lbl = lv_label_create(text_box);
        lv_label_set_text(sub_lbl, app->subtitle);
        lv_obj_set_width(sub_lbl, w - 10);
        lv_obj_set_style_text_align(sub_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_font(sub_lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(sub_lbl, lv_color_make(145, 155, 175), 0);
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
    int count = app_manager_get_count();
    if (count <= 0) {
        return 1;
    }
    int per_page = launcher_screen_get_cards_per_page();
    return (count + per_page - 1) / per_page;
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

    /* Fundo obsidiana escuro */
    lv_obj_set_style_bg_color(parent, lv_color_make(11, 13, 18), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    if (narrow) {
        /* 1. Barra de status slim (172x22) */
        lv_obj_t *status = lv_obj_create(parent);
        lv_obj_set_size(status, dw, 22);
        lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_opa(status, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(status, lv_color_make(26, 30, 42), 0);
        lv_obj_set_style_border_width(status, 1, 0);
        lv_obj_set_style_border_side(status, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_radius(status, 0, 0);
        lv_obj_set_style_pad_hor(status, 7, 0);
        lv_obj_set_style_pad_ver(status, 0, 0);
        lv_obj_set_scrollable(status, false);

        lv_obj_t *date_lbl = lv_label_create(status);
        lv_label_set_text(date_lbl, "-- --");
        lv_obj_set_style_text_font(date_lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(date_lbl, lv_color_make(145, 155, 175), 0);
        lv_obj_align(date_lbl, LV_ALIGN_LEFT_MID, 0, 0);
        if (refs != NULL) refs->date = date_lbl;

        create_status_icons(status, refs, 5);

        /* 2. Hero Clock + Botao de Configuracoes (172x42) */
        lv_obj_t *hero = lv_obj_create(parent);
        lv_obj_set_size(hero, dw, 42);
        lv_obj_align(hero, LV_ALIGN_TOP_MID, 0, 26);
        lv_obj_set_style_bg_opa(hero, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(hero, 0, 0);
        lv_obj_set_style_pad_hor(hero, 8, 0);
        lv_obj_set_style_pad_ver(hero, 0, 0);
        lv_obj_set_scrollable(hero, false);

        lv_obj_t *clock_lbl = lv_label_create(hero);
        lv_label_set_text(clock_lbl, "--:--");
        lv_obj_set_style_text_font(clock_lbl, &lv_font_montserrat_24, 0);
        lv_obj_set_style_text_color(clock_lbl, lv_color_make(255, 255, 255), 0);
        lv_obj_align(clock_lbl, LV_ALIGN_LEFT_MID, 0, 0);
        if (refs != NULL) refs->clock = clock_lbl;

        lv_obj_t *cfg_btn = create_settings_pill(hero, 38, 26, &lv_font_montserrat_14, 8);
        lv_obj_align(cfg_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    } else {
        /* Horizontal (320x28): relogio + data a esquerda; status + engrenagem a direita */
        lv_obj_t *top = lv_obj_create(parent);
        lv_obj_set_size(top, dw, 28);
        lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_color(top, lv_color_make(15, 18, 26), 0);
        lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(top, lv_color_make(26, 30, 42), 0);
        lv_obj_set_style_border_width(top, 1, 0);
        lv_obj_set_style_border_side(top, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_radius(top, 0, 0);
        lv_obj_set_style_pad_hor(top, 10, 0);
        lv_obj_set_style_pad_ver(top, 0, 0);
        lv_obj_set_scrollable(top, false);

        lv_obj_t *left = lv_obj_create(top);
        lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(left, 0, 0);
        lv_obj_set_style_pad_all(left, 0, 0);
        lv_obj_set_style_pad_column(left, 6, 0);
        lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(left, false);
        lv_obj_align(left, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *clock_lbl = lv_label_create(left);
        lv_label_set_text(clock_lbl, "--:--");
        lv_obj_set_style_text_font(clock_lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(clock_lbl, lv_color_make(255, 255, 255), 0);
        if (refs != NULL) refs->clock = clock_lbl;

        lv_obj_t *date_lbl = lv_label_create(left);
        lv_label_set_text(date_lbl, "-- --");
        lv_obj_set_style_text_font(date_lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(date_lbl, lv_color_make(140, 150, 170), 0);
        if (refs != NULL) refs->date = date_lbl;

        lv_obj_t *right = lv_obj_create(top);
        lv_obj_set_size(right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(right, 0, 0);
        lv_obj_set_style_pad_all(right, 0, 0);
        lv_obj_set_style_pad_column(right, 8, 0);
        lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(right, false);
        lv_obj_align(right, LV_ALIGN_RIGHT_MID, 0, 0);

        create_status_icons(right, refs, 6);
        (void)create_settings_pill(right, 26, 20, &lv_font_montserrat_10, 6);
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
    int page_apps = total_apps - start_idx;
    if (page_apps < 0) page_apps = 0;
    if (page_apps > per_page) page_apps = per_page;

    if (total_apps == 0 || page_apps == 0) {
        lv_obj_t *empty = lv_label_create(grid);
        lv_label_set_text(empty, "Nenhum aplicativo instalado");
        lv_obj_set_width(empty, dw - 24);
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(empty, lv_color_make(140, 145, 165), 0);
    } else if (narrow) {
        for (int slot = 0; slot < page_apps; slot++) {
            const app_desc_t *app = app_manager_get_at(start_idx + slot);
            if (app == NULL) {
                continue;
            }
            if (page_apps == 3) {
                if (slot == 0) {
                    create_featured_card(grid, app, 156, 82);
                } else {
                    create_vertical_card(grid, app, 74, 116, 40, 14);
                }
            } else if (page_apps <= 2) {
                create_featured_card(grid, app, 156, 84);
            } else {
                create_vertical_card(grid, app, 74, 98, 36, 13);
            }
        }
    } else {
        for (int slot = 0; slot < page_apps; slot++) {
            const app_desc_t *app = app_manager_get_at(start_idx + slot);
            if (app == NULL) {
                continue;
            }
            create_vertical_card(grid, app, 94, 104, 42, 13);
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
        lv_obj_set_style_bg_color(d, active ? lv_color_make(10, 132, 255) : lv_color_make(68, 72, 88), 0);
        lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_pad_all(d, 0, 0);
        lv_obj_set_scrollable(d, false);
    }

    update_status_cb(NULL);
    if (s_status_timer == NULL) {
        s_status_timer = lv_timer_create(update_status_cb, 1000, NULL);
    }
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
void launcher_screen_deinit(void) {}
#endif
