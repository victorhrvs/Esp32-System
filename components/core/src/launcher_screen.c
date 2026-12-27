#include "launcher_screen.h"
#include "app_manager.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_TESTING

static launcher_open_app_cb_t s_on_open_app = NULL;
static lv_timer_t *s_clock_timer = NULL;
static lv_obj_t *s_clock_labels[4] = {0};
static int s_clock_label_count = 0;

static void update_clocks_cb(lv_timer_t *t)
{
    (void)t;
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    char buf[16];
    if (lt != NULL) {
        snprintf(buf, sizeof(buf), "%02d:%02d", lt->tm_hour, lt->tm_min);
    } else {
        snprintf(buf, sizeof(buf), "--:--");
    }

    for (int i = 0; i < s_clock_label_count; i++) {
        if (s_clock_labels[i] != NULL) {
            const char *cur = lv_label_get_text(s_clock_labels[i]);
            if (cur == NULL || strcmp(cur, buf) != 0) {
                lv_label_set_text(s_clock_labels[i], buf);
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
                                 launcher_open_app_cb_t on_open_app)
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
    lv_obj_set_style_bg_color(parent, lv_color_make(18, 18, 24), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    /* Barra superior discreta */
    lv_obj_t *top = lv_obj_create(parent);
    lv_obj_set_size(top, dw, 26);
    lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(top, lv_color_make(30, 32, 44), 0);
    lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_radius(top, 0, 0);
    lv_obj_set_style_pad_hor(top, narrow ? 8 : 10, 0);
    lv_obj_set_style_pad_ver(top, 0, 0);
    lv_obj_set_scrollable(top, false);

    lv_obj_t *title = lv_label_create(top);
    lv_label_set_text(title, "Launcher");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(title, lv_color_make(240, 240, 240), 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *clock_lbl = lv_label_create(top);
    lv_label_set_text(clock_lbl, "--:--");
    lv_obj_set_style_text_font(clock_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(clock_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(clock_lbl, LV_ALIGN_RIGHT_MID, -16, 0);
    if (s_clock_label_count < 4) {
        s_clock_labels[s_clock_label_count++] = clock_lbl;
    }

    lv_obj_t *hint = lv_label_create(top);
    lv_label_set_text(hint, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(hint, lv_color_make(110, 120, 145), 0);
    lv_obj_align(hint, LV_ALIGN_RIGHT_MID, 0, 0);

    /* Área de cards (3x1 horizontal ou 2x2 vertical) */
    lv_obj_t *row = lv_obj_create(parent);
    if (narrow) {
        lv_obj_set_size(row, dw, dh - 56);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 30);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_style_pad_ver(row, 12, 0);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_set_style_pad_row(row, 10, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    } else {
        lv_obj_set_size(row, 320, 122);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 28);
        lv_obj_set_style_pad_hor(row, 12, 0);
        lv_obj_set_style_pad_ver(row, 8, 0);
        lv_obj_set_style_pad_column(row, 10, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    }
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);

    static lv_style_t s_card_style;
    static bool s_card_inited = false;
    if (!s_card_inited) {
        lv_style_init(&s_card_style);
        lv_style_set_bg_color(&s_card_style, lv_color_make(35, 35, 48));
        lv_style_set_bg_opa(&s_card_style, LV_OPA_COVER);
        lv_style_set_border_color(&s_card_style, lv_color_make(60, 60, 80));
        lv_style_set_border_width(&s_card_style, 1);
        lv_style_set_radius(&s_card_style, 10);
        lv_style_set_shadow_width(&s_card_style, 0);
        lv_style_set_pad_all(&s_card_style, 8);
        s_card_inited = true;
    }

    int start_idx = page_index * per_page;
    int total_apps = app_manager_get_count();
    if (total_apps == 0) {
        lv_obj_t *empty = lv_label_create(row);
        lv_label_set_text(empty, "Nenhum aplicativo instalado");
        lv_obj_set_width(empty, dw - 20);
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(empty, lv_color_make(140, 145, 165), 0);
    } else {
        for (int slot = 0; slot < per_page; slot++) {
            int app_idx = start_idx + slot;
            if (app_idx >= total_apps) {
                break;
            }
            const app_desc_t *app = app_manager_get_at(app_idx);
            if (app == NULL) {
                continue;
            }

            lv_obj_t *card = lv_button_create(row);
            lv_obj_set_size(card, narrow ? 74 : 92, narrow ? 112 : 104);
            lv_obj_add_style(card, &s_card_style, 0);
            if (narrow) {
                lv_obj_set_style_pad_all(card, 4, 0);
            }
            lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_row(card, 8, 0);
            lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)app->id);

            lv_obj_t *badge = lv_obj_create(card);
            lv_obj_set_size(badge, narrow ? 44 : 46, narrow ? 44 : 46);
            lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(badge, lv_color_hex(app->accent_color_hex ? app->accent_color_hex : 0x0056A5), 0);
            lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(badge, 0, 0);
            lv_obj_set_scrollable(badge, false);
            lv_obj_set_clickable(badge, false);

            lv_obj_t *icon = lv_label_create(badge);
            lv_label_set_text(icon, app->icon_symbol != NULL ? app->icon_symbol : LV_SYMBOL_PLAY);
            lv_obj_set_style_text_font(icon, &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(icon, lv_color_make(255, 255, 255), 0);
            lv_obj_center(icon);

            lv_obj_t *name_lbl = lv_label_create(card);
            lv_label_set_text(name_lbl, app->name);
            lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(name_lbl, lv_color_make(240, 240, 240), 0);
            lv_obj_set_style_text_align(name_lbl, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(name_lbl, narrow ? 66 : 82);
            lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_MODE_DOTS);
        }
    }

    /* Dots de paginação na base (inclui System Info como último ponto) */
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
        lv_obj_set_size(d, active ? 16 : 6, 6);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, active ? lv_color_make(0, 140, 255) : lv_color_make(75, 78, 95), 0);
        lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_pad_all(d, 0, 0);
        lv_obj_set_scrollable(d, false);
    }

    update_clocks_cb(NULL);
    if (s_clock_timer == NULL) {
        s_clock_timer = lv_timer_create(update_clocks_cb, 1000, NULL);
    }
}

void launcher_screen_deinit(void)
{
    if (s_clock_timer != NULL) {
        lv_timer_del(s_clock_timer);
        s_clock_timer = NULL;
    }
    memset(s_clock_labels, 0, sizeof(s_clock_labels));
    s_clock_label_count = 0;
}

#else
int launcher_screen_get_cards_per_page(void) { return LAUNCHER_CARDS_PER_PAGE; }
int launcher_screen_get_page_count(void) { return 1; }
void launcher_screen_create_page(lv_obj_t *parent, int page_index, int total_pages, launcher_open_app_cb_t on_open_app)
{
    (void)parent; (void)page_index; (void)total_pages; (void)on_open_app;
}
void launcher_screen_deinit(void) {}
#endif
