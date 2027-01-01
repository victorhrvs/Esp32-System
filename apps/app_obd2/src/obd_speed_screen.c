#include "obd_screens.h"
#include "ui_fonts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef HOST_TESTING

#define SUMMARY_COUNT 4

static lv_obj_t *s_speed_btn = NULL;
static lv_obj_t *s_lbl_speed = NULL;
static lv_obj_t *s_limit_sign = NULL;
static lv_obj_t *s_lbl_limit = NULL;
static lv_obj_t *s_lbl_radar = NULL;
static lv_obj_t *s_rings[SUMMARY_COUNT] = {0};
static lv_obj_t *s_dots[SUMMARY_COUNT] = {0};
static lv_obj_t *s_vals[SUMMARY_COUNT] = {0};
static char s_speed_cache[16] = "";
static char s_limit_cache[8] = "";
static char s_radar_cache[16] = "";
static char s_val_cache[SUMMARY_COUNT][24];
static obd_nav_cb_t s_nav_cb = NULL;
static bool s_narrow = false;

static void speed_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_nav_cb != NULL) {
        s_nav_cb(0); /* Dashboard */
    }
}

void obd_speed_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page)
{
    if (parent == NULL) return;
    obd_speed_screen_destroy();
    s_nav_cb = on_goto_page;

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    s_narrow = (dw < 240);

    lv_obj_set_style_bg_color(parent, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    s_speed_btn = lv_button_create(parent);
    lv_obj_set_size(s_speed_btn, s_narrow ? (dw - 8) : 190, s_narrow ? 160 : 96);
    lv_obj_align(s_speed_btn, LV_ALIGN_TOP_MID, 0, s_narrow ? 34 : 10);
    lv_obj_set_style_bg_opa(s_speed_btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_speed_btn, 0, 0);
    lv_obj_set_style_shadow_width(s_speed_btn, 0, 0);
    lv_obj_set_style_radius(s_speed_btn, 10, 0);
    lv_obj_add_event_cb(s_speed_btn, speed_click_cb, LV_EVENT_CLICKED, NULL);

    s_lbl_speed = lv_label_create(s_speed_btn);
    lv_label_set_text(s_lbl_speed, "--");
    lv_obj_set_width(s_lbl_speed, s_narrow ? 110 : 160);
    lv_obj_set_style_text_align(s_lbl_speed, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(205, 205, 205), 0);
    lv_obj_set_style_text_font(s_lbl_speed, &lv_font_montserrat_48, 0);
    lv_obj_align(s_lbl_speed, LV_ALIGN_CENTER, 0, s_narrow ? -12 : 0);
    lv_obj_set_style_transform_pivot_x(s_lbl_speed, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(s_lbl_speed, LV_PCT(50), 0);
    lv_obj_set_style_transform_scale(s_lbl_speed, s_narrow ? 384 : 512, 0);

    if (s_narrow) {
        lv_obj_t *unit = lv_label_create(s_speed_btn);
        lv_label_set_text(unit, "km/h");
        lv_obj_set_style_text_font(unit, &ui_font_14, 0);
        lv_obj_set_style_text_color(unit, lv_color_make(130, 140, 160), 0);
        lv_obj_align(unit, LV_ALIGN_BOTTOM_MID, 0, -14);
    }

    /* Placa circular R-19 (limite de velocidade da via / radar) */
    int32_t sign_sz = s_narrow ? 40 : 46;
    s_limit_sign = lv_obj_create(parent);
    lv_obj_set_size(s_limit_sign, sign_sz, sign_sz);
    lv_obj_align(s_limit_sign, LV_ALIGN_TOP_RIGHT, -8, s_narrow ? 6 : 14);
    lv_obj_set_scrollable(s_limit_sign, false);
    lv_obj_set_clickable(s_limit_sign, false);
    lv_obj_set_style_radius(s_limit_sign, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_limit_sign, lv_color_make(245, 245, 245), 0);
    lv_obj_set_style_bg_opa(s_limit_sign, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_limit_sign, lv_color_make(230, 0, 0), 0);
    lv_obj_set_style_border_width(s_limit_sign, s_narrow ? 4 : 5, 0);
    lv_obj_set_style_pad_all(s_limit_sign, 0, 0);
    lv_obj_set_hidden(s_limit_sign, true);

    s_lbl_limit = lv_label_create(s_limit_sign);
    lv_label_set_text(s_lbl_limit, "");
    lv_obj_set_style_text_color(s_lbl_limit, lv_color_make(16, 18, 24), 0);
    lv_obj_set_style_text_font(s_lbl_limit, s_narrow ? &lv_font_montserrat_16 : &lv_font_montserrat_20, 0);
    lv_obj_center(s_lbl_limit);

    s_lbl_radar = lv_label_create(parent);
    lv_label_set_text(s_lbl_radar, "");
    lv_obj_set_style_text_color(s_lbl_radar, lv_color_make(255, 70, 70), 0);
    lv_obj_set_style_text_font(s_lbl_radar, &ui_font_10, 0);
    lv_obj_align_to(s_lbl_radar, s_limit_sign, LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
    lv_obj_set_hidden(s_lbl_radar, true);

    static const char *k_sub_labels[SUMMARY_COUNT] = { "km/L", "Bat", "Agua", "Ar" };
    int32_t ring_sz = s_narrow ? 26 : 30;
    int32_t dot_sz = s_narrow ? 16 : 20;
    int32_t ring_y = s_narrow ? 242 : 114;

    for (int i = 0; i < SUMMARY_COUNT; i++) {
        int32_t cx = s_narrow ? (21 + (i * 43)) : (40 + (i * 80));
        lv_obj_t *ring = lv_obj_create(parent);
        lv_obj_set_size(ring, ring_sz, ring_sz);
        lv_obj_align(ring, LV_ALIGN_TOP_LEFT, cx - (ring_sz / 2), ring_y);
        lv_obj_set_scrollable(ring, false);
        lv_obj_set_clickable(ring, false);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(ring, lv_color_make(0, 0, 0), 0);
        lv_obj_set_style_border_color(ring, lv_color_make(110, 110, 110), 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_pad_all(ring, 0, 0);
        s_rings[i] = ring;

        lv_obj_t *dot = lv_obj_create(ring);
        lv_obj_set_size(dot, dot_sz, dot_sz);
        lv_obj_align(dot, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_scrollable(dot, false);
        lv_obj_set_clickable(dot, false);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_make(48, 48, 48), 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_pad_all(dot, 0, 0);
        s_dots[i] = dot;

        lv_obj_t *val = lv_label_create(parent);
        lv_label_set_text(val, "--");
        lv_obj_set_width(val, s_narrow ? 42 : 76);
        lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(val, lv_color_make(220, 220, 220), 0);
        lv_obj_set_style_text_font(val, s_narrow ? &ui_font_10 : &ui_font_12, 0);
        lv_obj_align_to(val, ring, LV_ALIGN_OUT_BOTTOM_MID, 0, 4);
        s_vals[i] = val;

        if (s_narrow) {
            lv_obj_t *sub = lv_label_create(parent);
            lv_label_set_text(sub, k_sub_labels[i]);
            lv_obj_set_width(sub, 42);
            lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_color(sub, lv_color_make(105, 110, 125), 0);
            lv_obj_set_style_text_font(sub, &ui_font_10, 0);
            lv_obj_align_to(sub, val, LV_ALIGN_OUT_BOTTOM_MID, 0, 1);
        }
    }
}

void obd_speed_screen_destroy(void)
{
    s_speed_btn = NULL;
    s_lbl_speed = NULL;
    s_limit_sign = NULL;
    s_lbl_limit = NULL;
    s_lbl_radar = NULL;
    memset(s_rings, 0, sizeof(s_rings));
    memset(s_dots, 0, sizeof(s_dots));
    memset(s_vals, 0, sizeof(s_vals));
    s_speed_cache[0] = '\0';
    s_limit_cache[0] = '\0';
    s_radar_cache[0] = '\0';
    memset(s_val_cache, 0, sizeof(s_val_cache));
    s_nav_cb = NULL;
}

static void set_dot(int idx, const char *str, uint8_t r, uint8_t g, uint8_t b)
{
    if (s_dots[idx] != NULL) {
        lv_obj_set_style_bg_color(s_dots[idx], lv_color_make(r, g, b), 0);
    }
    if (s_vals[idx] != NULL && str != NULL && strcmp(s_val_cache[idx], str) != 0) {
        snprintf(s_val_cache[idx], sizeof(s_val_cache[idx]), "%s", str);
        lv_label_set_text(s_vals[idx], s_val_cache[idx]);
    }
}

void obd_speed_screen_update(const obd_data_t *data, bool active_data,
                             float speed_kmh, bool speed_valid,
                             uint16_t speed_limit_kmh, uint16_t radar_dist_m,
                             bool blink_state)
{
    if (s_lbl_speed == NULL || data == NULL) return;

    char sbuf[16];
    if (!speed_valid || !isfinite(speed_kmh)) {
        snprintf(sbuf, sizeof(sbuf), "--");
    } else {
        int spd = (int)roundf(speed_kmh);
        if (spd < 0) spd = 0;
        snprintf(sbuf, sizeof(sbuf), "%d", spd);
    }
    if (strcmp(s_speed_cache, sbuf) != 0) {
        snprintf(s_speed_cache, sizeof(s_speed_cache), "%s", sbuf);
        lv_label_set_text(s_lbl_speed, s_speed_cache);
    }

    bool has_limit = (speed_limit_kmh > 0U);
    bool warning = (has_limit && speed_valid && isfinite(speed_kmh) &&
                    speed_kmh > (float)speed_limit_kmh);
    bool exceeded = (has_limit && speed_valid && isfinite(speed_kmh) &&
                     speed_kmh > (float)speed_limit_kmh + 5.0f);

    lv_color_t spd_col = lv_color_make(205, 205, 205);
    if (exceeded) {
        spd_col = lv_color_make(255, 50, 50);
    } else if (warning) {
        spd_col = lv_color_make(255, 200, 0);
    }
    lv_obj_set_style_text_color(s_lbl_speed, spd_col, 0);

    if (s_limit_sign != NULL && s_lbl_limit != NULL) {
        lv_obj_set_hidden(s_limit_sign, !has_limit);
        if (has_limit) {
            char lbuf[8];
            snprintf(lbuf, sizeof(lbuf), "%u", (unsigned)speed_limit_kmh);
            if (strcmp(s_limit_cache, lbuf) != 0) {
                snprintf(s_limit_cache, sizeof(s_limit_cache), "%s", lbuf);
                lv_label_set_text(s_lbl_limit, s_limit_cache);
            }
            lv_color_t border_col = (exceeded && blink_state)
                                        ? lv_color_make(150, 0, 0)
                                        : (exceeded ? lv_color_make(255, 35, 35) : lv_color_make(230, 0, 0));
            lv_obj_set_style_border_color(s_limit_sign, border_col, 0);
        }
    }

    if (s_lbl_radar != NULL) {
        bool show_radar = (has_limit && radar_dist_m > 0U);
        lv_obj_set_hidden(s_lbl_radar, !show_radar);
        if (show_radar) {
            char rbuf[16];
            snprintf(rbuf, sizeof(rbuf), "%um", (unsigned)radar_dist_m);
            if (strcmp(s_radar_cache, rbuf) != 0) {
                snprintf(s_radar_cache, sizeof(s_radar_cache), "%s", rbuf);
                lv_label_set_text(s_lbl_radar, s_radar_cache);
                lv_obj_align_to(s_lbl_radar, s_limit_sign, LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
            }
        }
    }

    if (!active_data) {
        for (int i = 0; i < SUMMARY_COUNT; i++) {
            set_dot(i, "--", 48, 48, 48);
        }
        if (s_rings[2] != NULL) {
            lv_obj_set_style_border_color(s_rings[2], lv_color_make(110, 110, 110), 0);
            lv_obj_set_style_text_color(s_vals[2], lv_color_make(220, 220, 220), 0);
        }
        return;
    }

    uint8_t r = 0, g = 0, b = 0;
    char buf[24];

    obd_color_consumption_rgb(data->fuel_cons, &r, &g, &b);
    snprintf(buf, sizeof(buf), s_narrow ? "%.1f" : "%.1fkm/L", data->fuel_cons);
    set_dot(0, buf, r, g, b);

    obd_color_voltage_rgb(data->voltage, &r, &g, &b);
    snprintf(buf, sizeof(buf), "%.1fV", data->voltage);
    set_dot(1, buf, r, g, b);

    obd_color_coolant_rgb(data->coolant_temp, &r, &g, &b);
    snprintf(buf, sizeof(buf), "%.0fC", data->coolant_temp);
    set_dot(2, buf, r, g, b);

    bool hot = (data->coolant_temp > 102.0f);
    if (s_rings[2] != NULL && s_vals[2] != NULL) {
        lv_color_t alert_col = (hot && blink_state) ? lv_color_make(180, 20, 20) : lv_color_make(110, 110, 110);
        lv_color_t val_col = (hot && blink_state) ? lv_color_make(255, 50, 50) : lv_color_make(220, 220, 220);
        lv_obj_set_style_border_color(s_rings[2], alert_col, 0);
        lv_obj_set_style_text_color(s_vals[2], val_col, 0);
    }

    obd_color_iat_rgb(data->iat, &r, &g, &b);
    snprintf(buf, sizeof(buf), "%.0fC", data->iat);
    set_dot(3, buf, r, g, b);
}

#else
void obd_speed_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page)
{
    (void)parent; (void)on_goto_page;
}
void obd_speed_screen_destroy(void) {}
void obd_speed_screen_update(const obd_data_t *data, bool active_data, float speed_kmh, bool speed_valid,
                             uint16_t speed_limit_kmh, uint16_t radar_dist_m, bool blink_state)
{
    (void)data; (void)active_data; (void)speed_kmh; (void)speed_valid;
    (void)speed_limit_kmh; (void)radar_dist_m; (void)blink_state;
}
#endif
