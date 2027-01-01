#include "obd_screens.h"
#include "ui_fonts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void obd_color_lerp_rgb(float t,
                        uint8_t r0, uint8_t g0, uint8_t b0,
                        uint8_t r1, uint8_t g1, uint8_t b1,
                        uint8_t *r_out, uint8_t *g_out, uint8_t *b_out)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    *r_out = (uint8_t)(r0 + (r1 - r0) * t);
    *g_out = (uint8_t)(g0 + (g1 - g0) * t);
    *b_out = (uint8_t)(b0 + (b1 - b0) * t);
}

void obd_color_consumption_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (val < 0.0f) val = 0.0f;
    if (val > 20.0f) val = 20.0f;
    if (val < 10.0f) {
        obd_color_lerp_rgb(val / 10.0f, 230, 0, 0, 255, 200, 0, r, g, b);
    } else {
        obd_color_lerp_rgb((val - 10.0f) / 10.0f, 255, 200, 0, 0, 168, 89, r, g, b);
    }
}

void obd_color_voltage_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (val < 11.5f) { *r = 230; *g = 0; *b = 0; }
    else if (val < 12.0f) obd_color_lerp_rgb((val - 11.5f) / 0.5f, 230, 0, 0, 255, 200, 0, r, g, b);
    else if (val <= 12.9f) { *r = 255; *g = 200; *b = 0; }
    else if (val < 13.5f) obd_color_lerp_rgb((val - 12.9f) / 0.6f, 255, 200, 0, 0, 168, 89, r, g, b);
    else if (val <= 14.8f) { *r = 0; *g = 168; *b = 89; }
    else if (val < 14.9f) obd_color_lerp_rgb((val - 14.8f) / 0.1f, 0, 168, 89, 255, 200, 0, r, g, b);
    else if (val < 15.0f) obd_color_lerp_rgb((val - 14.9f) / 0.1f, 255, 200, 0, 230, 0, 0, r, g, b);
    else { *r = 230; *g = 0; *b = 0; }
}

void obd_color_coolant_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (val < 70.0f) { *r = 0; *g = 86; *b = 165; }
    else if (val < 80.0f) obd_color_lerp_rgb((val - 70.0f) / 10.0f, 0, 86, 165, 0, 168, 89, r, g, b);
    else if (val <= 95.0f) { *r = 0; *g = 168; *b = 89; }
    else if (val < 96.0f) obd_color_lerp_rgb((val - 95.0f) / 1.0f, 0, 168, 89, 255, 160, 0, r, g, b);
    else if (val <= 102.0f) { *r = 255; *g = 160; *b = 0; }
    else if (val < 103.0f) obd_color_lerp_rgb((val - 102.0f) / 1.0f, 255, 160, 0, 230, 0, 0, r, g, b);
    else { *r = 230; *g = 0; *b = 0; }
}

void obd_color_iat_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (val < 35.0f) val = 35.0f;
    if (val > 55.0f) val = 55.0f;
    if (val < 45.0f) {
        obd_color_lerp_rgb((val - 35.0f) / 10.0f, 0, 168, 89, 255, 200, 0, r, g, b);
    } else {
        obd_color_lerp_rgb((val - 45.0f) / 10.0f, 255, 200, 0, 230, 0, 0, r, g, b);
    }
}

void obd_color_delta_rgb(float delta_kml, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!isfinite(delta_kml)) { *r = 89; *g = 89; *b = 89; return; }
    if (delta_kml <= -2.5f) { *r = 230; *g = 0; *b = 0; }
    else if (delta_kml < -1.0f) obd_color_lerp_rgb((delta_kml + 2.5f) / 1.5f, 230, 0, 0, 255, 160, 0, r, g, b);
    else if (delta_kml < 0.0f) obd_color_lerp_rgb((delta_kml + 1.0f) / 1.0f, 255, 160, 0, 255, 200, 0, r, g, b);
    else if (delta_kml < 0.8f) obd_color_lerp_rgb(delta_kml / 0.8f, 255, 200, 0, 0, 168, 89, r, g, b);
    else { *r = 0; *g = 168; *b = 89; }
}

void obd_color_throttle_rgb(float throttle_pct, float ideal_max, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!isfinite(throttle_pct)) { *r = 89; *g = 89; *b = 89; return; }
    if (throttle_pct <= ideal_max) { *r = 0; *g = 168; *b = 89; }
    else if (throttle_pct < ideal_max + 8.0f) obd_color_lerp_rgb((throttle_pct - ideal_max) / 8.0f, 0, 168, 89, 255, 200, 0, r, g, b);
    else if (throttle_pct < ideal_max + 18.0f) obd_color_lerp_rgb((throttle_pct - (ideal_max + 8.0f)) / 10.0f, 255, 200, 0, 230, 0, 0, r, g, b);
    else { *r = 230; *g = 0; *b = 0; }
}

#ifndef HOST_TESTING

typedef struct {
    lv_obj_t *hit_btn;
    lv_obj_t *bar;
    lv_obj_t *lbl_val;
    lv_obj_t *lbl_warn;
    lv_obj_t *lbl_name;
    lv_obj_t *ticks[11];
    char val_cache[24];
    char warn_cache[24];
} dash_col_t;

static dash_col_t s_cols[4];
static lv_obj_t *s_speed_pill = NULL;
static lv_obj_t *s_lbl_speed = NULL;
static lv_obj_t *s_limit_sign = NULL;
static lv_obj_t *s_lbl_limit = NULL;
static char s_speed_cache[16] = "";
static char s_limit_cache[8] = "";
static obd_nav_cb_t s_nav_cb = NULL;
static obd_action_cb_t s_prio_cb = NULL;

static lv_style_t s_bar_bg_style;
static lv_style_t s_bar_indic_style;
static bool s_styles_inited = false;

static void set_lbl_cached(lv_obj_t *lbl, char *cache, size_t sz, const char *txt)
{
    if (lbl == NULL || txt == NULL) return;
    if (strcmp(cache, txt) != 0) {
        snprintf(cache, sz, "%s", txt);
        lv_label_set_text(lbl, cache);
    }
}

static void speed_pill_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_nav_cb != NULL) {
        s_nav_cb(2); /* Velocimetro */
    }
}

static void col_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    obd_priority_t target = OBD_PRIORITY_NONE;
    if (idx == 0) target = OBD_PRIORITY_CONSUMPTION;
    else if (idx == 1) target = OBD_PRIORITY_VOLTAGE;
    else if (idx == 2) target = OBD_PRIORITY_COOLANT;
    else if (idx == 3) target = OBD_PRIORITY_IAT;

    if (idx == 0) {
        obd_reader_set_priority(OBD_PRIORITY_CONSUMPTION);
        obd_dash_screen_update_highlight(OBD_PRIORITY_CONSUMPTION);
        if (s_prio_cb != NULL) s_prio_cb();
        if (s_nav_cb != NULL) s_nav_cb(1); /* Eficiencia */
        return;
    }

    obd_priority_t next = (obd_reader_get_priority() == target) ? OBD_PRIORITY_NONE : target;
    obd_reader_set_priority(next);
    obd_dash_screen_update_highlight(next);
    if (s_prio_cb != NULL) s_prio_cb();
}

void obd_dash_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page, obd_action_cb_t on_priority_changed)
{
    if (parent == NULL) return;
    obd_dash_screen_destroy();
    s_nav_cb = on_goto_page;
    s_prio_cb = on_priority_changed;

    lv_obj_set_style_bg_color(parent, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    if (!s_styles_inited) {
        lv_style_init(&s_bar_bg_style);
        lv_style_set_bg_color(&s_bar_bg_style, lv_color_make(48, 48, 48));
        lv_style_set_bg_opa(&s_bar_bg_style, LV_OPA_COVER);
        lv_style_set_border_color(&s_bar_bg_style, lv_color_make(117, 117, 117));
        lv_style_set_border_width(&s_bar_bg_style, 2);
        lv_style_set_radius(&s_bar_bg_style, LV_RADIUS_CIRCLE);

        lv_style_init(&s_bar_indic_style);
        lv_style_set_bg_opa(&s_bar_indic_style, LV_OPA_COVER);
        lv_style_set_radius(&s_bar_indic_style, LV_RADIUS_CIRCLE);
        s_styles_inited = true;
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    bool narrow = (dw < 240);

    /* Dynamic Island de velocidade no topo (item HID 0) */
    s_speed_pill = lv_button_create(parent);
    lv_obj_set_size(s_speed_pill, narrow ? 84 : 72, 24);
    lv_obj_align(s_speed_pill, LV_ALIGN_TOP_MID, 0, narrow ? 4 : 2);
    lv_obj_set_style_radius(s_speed_pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_speed_pill, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(s_speed_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_speed_pill, lv_color_make(75, 75, 82), 0);
    lv_obj_set_style_border_width(s_speed_pill, 1, 0);
    lv_obj_set_style_shadow_width(s_speed_pill, 0, 0);
    lv_obj_set_style_pad_all(s_speed_pill, 0, 0);
    lv_obj_set_ext_click_area(s_speed_pill, 12);
    lv_obj_add_event_cb(s_speed_pill, speed_pill_click_cb, LV_EVENT_CLICKED, NULL);

    s_lbl_speed = lv_label_create(s_speed_pill);
    lv_label_set_text(s_lbl_speed, "-- km/h");
    s_speed_cache[0] = '\0';
    lv_obj_set_style_text_font(s_lbl_speed, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(240, 240, 240), 0);
    lv_obj_center(s_lbl_speed);

    /* Mini-placa R-19 ao lado da Dynamic Island */
    s_limit_sign = lv_obj_create(parent);
    lv_obj_set_size(s_limit_sign, 24, 24);
    lv_obj_align_to(s_limit_sign, s_speed_pill, LV_ALIGN_OUT_RIGHT_MID, 6, 0);
    lv_obj_set_scrollable(s_limit_sign, false);
    lv_obj_set_clickable(s_limit_sign, false);
    lv_obj_set_style_radius(s_limit_sign, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_limit_sign, lv_color_make(245, 245, 245), 0);
    lv_obj_set_style_bg_opa(s_limit_sign, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_limit_sign, lv_color_make(230, 0, 0), 0);
    lv_obj_set_style_border_width(s_limit_sign, 3, 0);
    lv_obj_set_style_pad_all(s_limit_sign, 0, 0);
    lv_obj_set_hidden(s_limit_sign, true);

    s_lbl_limit = lv_label_create(s_limit_sign);
    lv_label_set_text(s_lbl_limit, "");
    s_limit_cache[0] = '\0';
    lv_obj_set_style_text_font(s_lbl_limit, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_lbl_limit, lv_color_make(16, 18, 24), 0);
    lv_obj_center(s_lbl_limit);

    static const char *k_names[4] = {
        "Consumo 10s",
        "Voltagem",
        "Arrefecimento",
        "Ar Admissao",
    };
    static const char *k_names_narrow[4] = {
        "Consumo",
        "Voltagem",
        "Arrefec.",
        "Admissao",
    };
    static const int32_t k_ncol_x[4] = { 2, 88, 2, 88 };
    static const int32_t k_ncol_y[4] = { 32, 32, 176, 176 };

    int32_t cell_w = narrow ? 82 : 76;
    int32_t cell_h = narrow ? 138 : 140;
    int32_t bar_x = narrow ? 34 : 31;
    int32_t bar_y = narrow ? 15 : 14;
    int32_t bar_h = narrow ? 98 : 108;

    for (int i = 0; i < 4; i++) {
        int32_t cx_pos = narrow ? k_ncol_x[i] : (40 + (i * 80) - 38);
        int32_t cy_pos = narrow ? k_ncol_y[i] : 28;
        dash_col_t *c = &s_cols[i];

        /* Wrapper transparente clicavel para touch + foco HID (itens 1..4) */
        c->hit_btn = lv_button_create(parent);
        lv_obj_set_size(c->hit_btn, cell_w, cell_h);
        lv_obj_set_pos(c->hit_btn, cx_pos, cy_pos);
        lv_obj_set_style_bg_opa(c->hit_btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(c->hit_btn, 0, 0);
        lv_obj_set_style_shadow_width(c->hit_btn, 0, 0);
        lv_obj_set_style_radius(c->hit_btn, 8, 0);
        lv_obj_set_style_pad_all(c->hit_btn, 0, 0);
        lv_obj_set_scrollable(c->hit_btn, false);
        lv_obj_add_event_cb(c->hit_btn, col_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        /* Barra vertical 14px */
        c->bar = lv_bar_create(c->hit_btn);
        lv_obj_set_size(c->bar, 14, bar_h);
        lv_obj_set_pos(c->bar, bar_x, bar_y);
        lv_bar_set_range(c->bar, 0, 100);
        lv_bar_set_value(c->bar, 0, LV_ANIM_OFF);
        lv_obj_add_style(c->bar, &s_bar_bg_style, LV_PART_MAIN);
        lv_obj_add_style(c->bar, &s_bar_indic_style, LV_PART_INDICATOR);
        lv_obj_set_clickable(c->bar, false);

        /* 11 ticks a direita */
        for (int t = 0; t <= 10; t++) {
            int is_major = (t == 0 || t == 5 || t == 10);
            lv_obj_t *tick = lv_obj_create(c->hit_btn);
            c->ticks[t] = tick;
            lv_obj_set_size(tick, is_major ? 8 : 4, 2);
            lv_obj_set_scrollable(tick, false);
            lv_obj_set_clickable(tick, false);
            lv_obj_set_style_bg_color(tick, lv_color_make(89, 89, 89), 0);
            lv_obj_set_style_bg_opa(tick, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(tick, 0, 0);
            lv_obj_set_style_radius(tick, 0, 0);
            lv_obj_set_style_pad_all(tick, 0, 0);
            int ty = bar_y + ((bar_h - 2) * (10 - t)) / 10;
            lv_obj_set_pos(tick, bar_x + 14 + 4, ty);
        }

        /* Label vertical rotacionado */
        c->lbl_name = lv_label_create(c->hit_btn);
        lv_label_set_text(c->lbl_name, narrow ? k_names_narrow[i] : k_names[i]);
        lv_obj_set_style_text_font(c->lbl_name, &ui_font_10, 0);
        lv_obj_set_style_text_color(c->lbl_name, lv_color_make(89, 89, 89), 0);
        lv_obj_set_pos(c->lbl_name, narrow ? 18 : 16, narrow ? 110 : 118);
        lv_obj_set_style_transform_pivot_x(c->lbl_name, 0, 0);
        lv_obj_set_style_transform_pivot_y(c->lbl_name, 0, 0);
        lv_obj_set_style_transform_angle(c->lbl_name, 2700, 0);

        /* Aviso vermelho no topo */
        c->lbl_warn = lv_label_create(c->hit_btn);
        lv_label_set_text(c->lbl_warn, "");
        lv_obj_set_width(c->lbl_warn, cell_w - 2);
        lv_obj_set_style_text_align(c->lbl_warn, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(c->lbl_warn, &ui_font_10, 0);
        lv_obj_set_style_text_color(c->lbl_warn, lv_color_make(255, 50, 50), 0);
        lv_obj_align(c->lbl_warn, LV_ALIGN_TOP_MID, 0, 0);

        /* Valor abaixo da barra */
        c->lbl_val = lv_label_create(c->hit_btn);
        lv_label_set_text(c->lbl_val, "--");
        lv_obj_set_width(c->lbl_val, cell_w - 2);
        lv_obj_set_style_text_align(c->lbl_val, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(c->lbl_val, &ui_font_12, 0);
        lv_obj_set_style_text_color(c->lbl_val, lv_color_make(220, 220, 220), 0);
        lv_obj_align(c->lbl_val, LV_ALIGN_BOTTOM_MID, 0, -2);
    }

    obd_dash_screen_update_highlight(obd_reader_get_priority());
}

void obd_dash_screen_destroy(void)
{
    memset(s_cols, 0, sizeof(s_cols));
    s_speed_pill = NULL;
    s_lbl_speed = NULL;
    s_limit_sign = NULL;
    s_lbl_limit = NULL;
    s_speed_cache[0] = '\0';
    s_limit_cache[0] = '\0';
    s_nav_cb = NULL;
    s_prio_cb = NULL;
    if (s_styles_inited) {
        lv_style_reset(&s_bar_bg_style);
        lv_style_reset(&s_bar_indic_style);
        s_styles_inited = false;
    }
}

void obd_dash_screen_update_highlight(obd_priority_t prio)
{
    const obd_priority_t map[4] = {
        OBD_PRIORITY_CONSUMPTION,
        OBD_PRIORITY_VOLTAGE,
        OBD_PRIORITY_COOLANT,
        OBD_PRIORITY_IAT,
    };
    for (int i = 0; i < 4; i++) {
        if (s_cols[i].bar == NULL) continue;
        bool active = (prio == map[i]);
        lv_obj_set_style_border_color(s_cols[i].bar,
                                      active ? lv_color_make(0, 86, 165) : lv_color_make(117, 117, 117),
                                      LV_PART_MAIN);
        lv_obj_set_style_border_width(s_cols[i].bar, active ? 4 : 2, LV_PART_MAIN);
    }
}

static void update_single_col(int idx, int pct, uint8_t r, uint8_t g, uint8_t b,
                              const char *val_str, const char *warn_str)
{
    dash_col_t *c = &s_cols[idx];
    if (c->bar == NULL) return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    lv_bar_set_value(c->bar, pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(c->bar, lv_color_make(r, g, b), LV_PART_INDICATOR);
    set_lbl_cached(c->lbl_val, c->val_cache, sizeof(c->val_cache), val_str);
    set_lbl_cached(c->lbl_warn, c->warn_cache, sizeof(c->warn_cache), warn_str);
}

void obd_dash_screen_update(const obd_data_t *data, bool active_data,
                            float speed_kmh, bool speed_valid,
                            uint16_t speed_limit_kmh, uint16_t radar_dist_m,
                            bool blink_state)
{
    (void)radar_dist_m;
    if (s_cols[0].bar == NULL || data == NULL) return;

    char sbuf[16];
    if (speed_valid && isfinite(speed_kmh)) {
        int spd = (int)roundf(speed_kmh);
        if (spd < 0) spd = 0;
        snprintf(sbuf, sizeof(sbuf), "%d km/h", spd);
    } else {
        snprintf(sbuf, sizeof(sbuf), "-- km/h");
    }
    set_lbl_cached(s_lbl_speed, s_speed_cache, sizeof(s_speed_cache), sbuf);

    bool has_limit = (speed_limit_kmh > 0U);
    bool warning = (has_limit && speed_valid && isfinite(speed_kmh) &&
                    speed_kmh > (float)speed_limit_kmh);
    bool exceeded = (has_limit && speed_valid && isfinite(speed_kmh) &&
                     speed_kmh > (float)speed_limit_kmh + 5.0f);

    if (s_speed_pill != NULL && s_lbl_speed != NULL) {
        if (exceeded) {
            lv_color_t border_col = blink_state ? lv_color_make(150, 0, 0) : lv_color_make(230, 0, 0);
            lv_obj_set_style_border_color(s_speed_pill, border_col, 0);
            lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(255, 70, 70), 0);
        } else if (warning) {
            lv_obj_set_style_border_color(s_speed_pill, lv_color_make(180, 140, 0), 0);
            lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(255, 200, 0), 0);
        } else {
            lv_obj_set_style_border_color(s_speed_pill, lv_color_make(75, 75, 82), 0);
            lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(240, 240, 240), 0);
        }
    }

    if (s_limit_sign != NULL && s_lbl_limit != NULL) {
        lv_obj_set_hidden(s_limit_sign, !has_limit);
        if (has_limit) {
            char lbuf[8];
            snprintf(lbuf, sizeof(lbuf), "%u", (unsigned)speed_limit_kmh);
            set_lbl_cached(s_lbl_limit, s_limit_cache, sizeof(s_limit_cache), lbuf);
            lv_color_t ring_col = (exceeded && blink_state)
                                      ? lv_color_make(150, 0, 0)
                                      : lv_color_make(230, 0, 0);
            lv_obj_set_style_border_color(s_limit_sign, ring_col, 0);
        }
    }

    if (!active_data) {
        for (int i = 0; i < 4; i++) {
            update_single_col(i, 0, 48, 48, 48, "--", "");
        }
        return;
    }

    uint8_t r = 48, g = 48, b = 48;
    char vbuf[24];
    char wbuf[24];

    /* 0. Consumo (0..25 km/L) */
    obd_color_consumption_rgb(data->fuel_cons, &r, &g, &b);
    snprintf(vbuf, sizeof(vbuf), "%.1fkm/L", data->fuel_cons);
    snprintf(wbuf, sizeof(wbuf), "%s", (data->fuel_cons < 0.0f || data->fuel_cons > 25.0f) ? "!" : "");
    update_single_col(0, (int)((data->fuel_cons / 25.0f) * 100.0f), r, g, b, vbuf, wbuf);

    /* 1. Voltagem (9.0..15.5 V) */
    obd_color_voltage_rgb(data->voltage, &r, &g, &b);
    snprintf(vbuf, sizeof(vbuf), "%.1fV", data->voltage);
    snprintf(wbuf, sizeof(wbuf), "%s", (data->voltage < 11.5f || data->voltage > 15.0f) ? "!" : "");
    update_single_col(1, (int)(((data->voltage - 9.0f) / 6.5f) * 100.0f), r, g, b, vbuf, wbuf);

    /* 2. Arrefecimento (0..105 C, alerta piscante > 102 C) */
    obd_color_coolant_rgb(data->coolant_temp, &r, &g, &b);
    bool hot_alert = (data->coolant_temp > 102.0f);
    snprintf(vbuf, sizeof(vbuf), "%.0fC", data->coolant_temp);
    snprintf(wbuf, sizeof(wbuf), "%s", hot_alert ? "ALTA!" : "");
    update_single_col(2, (int)((data->coolant_temp / 105.0f) * 100.0f), r, g, b, vbuf, wbuf);

    lv_color_t tick_col = (hot_alert && blink_state) ? lv_color_make(180, 20, 20) : lv_color_make(89, 89, 89);
    lv_color_t bg_col = (hot_alert && blink_state) ? lv_color_make(180, 20, 20) : lv_color_make(48, 48, 48);
    lv_obj_set_style_bg_color(s_cols[2].bar, bg_col, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_cols[2].lbl_name, tick_col, 0);
    for (int t = 0; t <= 10; t++) {
        if (s_cols[2].ticks[t] != NULL) {
            lv_obj_set_style_bg_color(s_cols[2].ticks[t], tick_col, 0);
        }
    }

    /* 3. Ar de Admissao (0..80 C) */
    obd_color_iat_rgb(data->iat, &r, &g, &b);
    snprintf(vbuf, sizeof(vbuf), "%.0fC", data->iat);
    snprintf(wbuf, sizeof(wbuf), "%s", (data->iat > 65.0f) ? "!" : "");
    update_single_col(3, (int)((data->iat / 80.0f) * 100.0f), r, g, b, vbuf, wbuf);
}

#else
void obd_dash_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page, obd_action_cb_t on_priority_changed)
{
    (void)parent; (void)on_goto_page; (void)on_priority_changed;
}
void obd_dash_screen_destroy(void) {}
void obd_dash_screen_update(const obd_data_t *data, bool active_data, float speed_kmh, bool speed_valid,
                            uint16_t speed_limit_kmh, uint16_t radar_dist_m, bool blink_state)
{
    (void)data; (void)active_data; (void)speed_kmh; (void)speed_valid;
    (void)speed_limit_kmh; (void)radar_dist_m; (void)blink_state;
}
void obd_dash_screen_update_highlight(obd_priority_t prio) { (void)prio; }
#endif
