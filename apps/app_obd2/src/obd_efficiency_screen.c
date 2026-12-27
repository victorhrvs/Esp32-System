#include "obd_screens.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef HOST_TESTING

#define TPS_BAR_DISPLAY_MAX 60.0f
#define TPS_BAR_X           248
#define TPS_BAR_Y           34
#define TPS_BAR_W           14
#define TPS_BAR_H           110
#define TPS_OVL_X           (TPS_BAR_X - 8)
#define TPS_OVL_Y           (TPS_BAR_Y - 4)
#define TPS_OVL_W           (TPS_BAR_W + 16)
#define TPS_OVL_H           (TPS_BAR_H + 8)

static lv_obj_t *s_lbl_cons = NULL;
static lv_obj_t *s_pill_delta = NULL;
static lv_obj_t *s_lbl_delta = NULL;
static lv_obj_t *s_lbl_10s = NULL;
static lv_obj_t *s_speed_pill = NULL;
static lv_obj_t *s_lbl_speed = NULL;
static lv_obj_t *s_lbl_trip = NULL;
static lv_obj_t *s_chart_btn = NULL;
static lv_obj_t *s_bar_tps = NULL;
static lv_obj_t *s_tps_ovl = NULL;
static lv_obj_t *s_lbl_ideal = NULL;
static lv_obj_t *s_lbl_tps_val = NULL;

static lv_style_t s_style_bar_bg;
static lv_style_t s_style_bar_indic;
static bool s_styles_inited = false;

static eff_snapshot_t s_snap;
static bool s_has_snap = false;
static obd_nav_cb_t s_nav_cb = NULL;
static bool s_narrow = false;

static char s_c_cons[24] = "";
static char s_c_delta[16] = "";
static char s_c_trip[24] = "";
static char s_c_speed[16] = "";
static char s_c_ideal[24] = "";
static char s_c_tps[16] = "";
static char s_x_ticks[7][8];
static char s_y_ticks[7][8];
static char s_chart_delta_str[12];

static float clampf_l(float v, float mn, float mx)
{
    if (v < mn) return mn;
    if (v > mx) return mx;
    return v;
}

static int32_t map_x(float v, const eff_axis_bounds_t *b, int32_t px1, int32_t px2)
{
    float sp = (b->x_max - b->x_min < 1.0f) ? 1.0f : (b->x_max - b->x_min);
    return px1 + (int32_t)lroundf(clampf_l((v - b->x_min) / sp, 0.0f, 1.0f) * (float)(px2 - px1));
}

static int32_t map_y(float kml, const eff_axis_bounds_t *b, int32_t py1, int32_t py2)
{
    float sp = (b->y_max - b->y_min < 1.0f) ? 1.0f : (b->y_max - b->y_min);
    return py2 - (int32_t)lroundf(clampf_l((kml - b->y_min) / sp, 0.0f, 1.0f) * (float)(py2 - py1));
}

static int32_t map_tps_y(float pct, int32_t top, int32_t h)
{
    return top + h - (int32_t)lroundf(clampf_l(pct / TPS_BAR_DISPLAY_MAX, 0.0f, 1.0f) * (float)h);
}

static int32_t map_tps_x(float pct, int32_t left, int32_t w)
{
    return left + (int32_t)lroundf(clampf_l(pct / TPS_BAR_DISPLAY_MAX, 0.0f, 1.0f) * (float)w);
}

static void set_lbl(lv_obj_t *lbl, char *cache, size_t sz, const char *txt)
{
    if (lbl == NULL || txt == NULL) return;
    if (strcmp(cache, txt) != 0) {
        snprintf(cache, sz, "%s", txt);
        lv_label_set_text(lbl, cache);
    }
}

static void chart_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_nav_cb != NULL) {
        s_nav_cb(0); /* Dashboard */
    }
}

static void speed_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_nav_cb != NULL) {
        s_nav_cb(2); /* Velocimetro */
    }
}

static void chart_draw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;
    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (obj == NULL || layer == NULL) return;

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    const int32_t px1 = s_narrow ? (coords.x1 + 24) : (coords.x1 + 26);
    const int32_t px2 = s_narrow ? (coords.x2 - 8) : (coords.x1 + 224);
    const int32_t py1 = coords.y1 + 6;
    const int32_t py2 = s_narrow ? (coords.y2 - 20) : (coords.y1 + 116);
    const eff_axis_bounds_t *b = &s_snap.bounds;

    /* Grade discreta */
    lv_draw_line_dsc_t gd;
    lv_draw_line_dsc_init(&gd);
    gd.color = lv_color_make(35, 35, 42);
    gd.width = 1;
    gd.opa = LV_OPA_COVER;

    lv_draw_label_dsc_t tl;
    lv_draw_label_dsc_init(&tl);
    tl.font = &lv_font_montserrat_10;
    tl.color = lv_color_make(89, 89, 89);
    tl.opa = LV_OPA_COVER;

    float xs = (b->x_step >= 1.0f) ? b->x_step : 10.0f;
    int xi = 0;
    for (float xv = b->x_min; xv <= b->x_max + 0.01f && xi < 7; xv += xs) {
        int32_t gx = map_x(xv, b, px1, px2);
        gd.p1.x = gx; gd.p1.y = py1; gd.p2.x = gx; gd.p2.y = py2;
        lv_draw_line(layer, &gd);
        snprintf(s_x_ticks[xi], sizeof(s_x_ticks[xi]), "%.0f", xv);
        tl.text = s_x_ticks[xi];
        tl.align = LV_TEXT_ALIGN_CENTER;
        lv_area_t la = { gx - 12, py2 + 3, gx + 12, py2 + 15 };
        lv_draw_label(layer, &tl, &la);
        xi++;
    }

    float ys = (b->y_step >= 1.0f) ? b->y_step : 2.0f;
    int yi = 0;
    for (float yv = b->y_min; yv <= b->y_max + 0.01f && yi < 7; yv += ys) {
        int32_t gy = map_y(yv, b, py1, py2);
        gd.p1.x = px1; gd.p1.y = gy; gd.p2.x = px2; gd.p2.y = gy;
        lv_draw_line(layer, &gd);
        snprintf(s_y_ticks[yi], sizeof(s_y_ticks[yi]), "%.0f", yv);
        tl.text = s_y_ticks[yi];
        tl.align = LV_TEXT_ALIGN_RIGHT;
        lv_area_t la = { coords.x1 + 2, gy - 6, px1 - 4, gy + 6 };
        lv_draw_label(layer, &tl, &la);
        yi++;
    }

    lv_draw_border_dsc_t bd;
    lv_draw_border_dsc_init(&bd);
    bd.color = lv_color_make(50, 52, 62);
    bd.width = 1;
    bd.opa = LV_OPA_COVER;
    lv_area_t box = { px1, py1, px2, py2 };
    lv_draw_border(layer, &bd, &box);

    /* Curva tracejada esperada Civic LX 2005 */
    lv_draw_line_dsc_t cd;
    lv_draw_line_dsc_init(&cd);
    cd.color = lv_color_make(120, 120, 120);
    cd.width = 2;
    cd.dash_width = 5;
    cd.dash_gap = 4;
    cd.opa = LV_OPA_90;
    for (int i = 0; i < 8; i++) {
        float x0 = b->x_min + ((b->x_max - b->x_min) * (float)i) / 8.0f;
        float x1 = b->x_min + ((b->x_max - b->x_min) * (float)(i + 1)) / 8.0f;
        cd.p1.x = map_x(x0, b, px1, px2);
        cd.p1.y = map_y(eff_model_expected_kml(x0), b, py1, py2);
        cd.p2.x = map_x(x1, b, px1, px2);
        cd.p2.y = map_y(eff_model_expected_kml(x1), b, py1, py2);
        lv_draw_line(layer, &cd);
    }

    /* Marcador medio da viagem */
    if (s_has_snap && s_snap.trip_valid) {
        int32_t vx = map_x(s_snap.trip_avg_speed_kmh, b, px1, px2);
        int32_t vy = map_y(s_snap.trip_avg_kml, b, py1, py2);
        uint8_t r = 0, g = 168, bl = 89;
        obd_color_delta_rgb(s_snap.trip_avg_kml - eff_model_expected_kml(s_snap.trip_avg_speed_kmh), &r, &g, &bl);
        lv_draw_rect_dsc_t td;
        lv_draw_rect_dsc_init(&td);
        td.radius = LV_RADIUS_CIRCLE;
        td.bg_color = lv_color_make(r, g, bl);
        td.bg_opa = LV_OPA_COVER;
        td.border_color = lv_color_make(102, 107, 102);
        td.border_width = 2;
        lv_area_t ta = { vx - 5, vy - 5, vx + 5, vy + 5 };
        lv_draw_rect(layer, &td, &ta);
    }

    /* Trilha 0-10s */
    if (s_has_snap && s_snap.live_valid && s_snap.trail_count > 0) {
        static const lv_opa_t k_opa[EFF_TRAIL_MAX_POINTS] = { 255, 200, 150, 105, 68, 40 };
        int cnt = (s_snap.trail_count > EFF_TRAIL_MAX_POINTS) ? EFF_TRAIL_MAX_POINTS : s_snap.trail_count;
        lv_draw_line_dsc_t sd;
        lv_draw_line_dsc_init(&sd);
        sd.width = 2;
        for (int i = 0; i < cnt - 1; i++) {
            int age = (cnt - 1) - (i + 1);
            if (age < 0) age = 0;
            if (age >= EFF_TRAIL_MAX_POINTS) age = EFF_TRAIL_MAX_POINTS - 1;
            uint8_t r = 0, g = 168, bl = 89;
            obd_color_delta_rgb(s_snap.trail[i + 1].delta_kml, &r, &g, &bl);
            sd.color = lv_color_make(r, g, bl);
            sd.opa = k_opa[age];
            sd.p1.x = map_x(s_snap.trail[i].speed_kmh, b, px1, px2);
            sd.p1.y = map_y(s_snap.trail[i].kml, b, py1, py2);
            sd.p2.x = map_x(s_snap.trail[i + 1].speed_kmh, b, px1, px2);
            sd.p2.y = map_y(s_snap.trail[i + 1].kml, b, py1, py2);
            lv_draw_line(layer, &sd);
        }

        int last = cnt - 1;
        int32_t x0 = map_x(s_snap.trail[last].speed_kmh, b, px1, px2);
        int32_t y0 = map_y(s_snap.trail[last].kml, b, py1, py2);
        uint8_t lr = 0, lg = 168, lb = 89;
        obd_color_delta_rgb(s_snap.delta_kml, &lr, &lg, &lb);
        lv_draw_rect_dsc_t hd;
        lv_draw_rect_dsc_init(&hd);
        hd.radius = LV_RADIUS_CIRCLE;
        hd.bg_color = lv_color_make(lr, lg, lb);
        hd.bg_opa = LV_OPA_COVER;
        lv_area_t ha = { x0 - 4, y0 - 4, x0 + 4, y0 + 4 };
        lv_draw_rect(layer, &hd, &ha);

        snprintf(s_chart_delta_str, sizeof(s_chart_delta_str), "%+.1f", s_snap.delta_kml);
        lv_draw_label_dsc_t dl;
        lv_draw_label_dsc_init(&dl);
        dl.font = &lv_font_montserrat_10;
        dl.color = lv_color_make(lr, lg, lb);
        dl.text = s_chart_delta_str;
        lv_area_t da;
        if (x0 + 36 > px2) {
            dl.align = LV_TEXT_ALIGN_RIGHT;
            da.x1 = x0 - 36;
            da.x2 = x0 - 6;
        } else {
            dl.align = LV_TEXT_ALIGN_LEFT;
            da.x1 = x0 + 6;
            da.x2 = x0 + 40;
        }
        da.y1 = y0 - 6;
        da.y2 = y0 + 6;
        lv_draw_label(layer, &dl, &da);
    } else if (!s_has_snap || (!s_snap.live_valid && !s_snap.trip_valid)) {
        tl.text = "Aguardando OBD...";
        tl.align = LV_TEXT_ALIGN_CENTER;
        lv_area_t wa = { px1 + 10, (py1 + py2) / 2 - 6, px2 - 10, (py1 + py2) / 2 + 8 };
        lv_draw_label(layer, &tl, &wa);
    }
}

static void tps_overlay_draw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN || !s_has_snap) return;
    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (obj == NULL || layer == NULL) return;

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);

    if (s_narrow) {
        int32_t bx1 = coords.x1 + 4;
        int32_t bw = (coords.x2 - coords.x1) - 8;
        int32_t by1 = coords.y1 + 8;
        int32_t by2 = by1 + 14;

        if (s_snap.trip_valid) {
            int32_t x_avg = map_tps_x(s_snap.trip_avg_throttle_pct, bx1, bw);
            lv_draw_line_dsc_t ad;
            lv_draw_line_dsc_init(&ad);
            ad.color = lv_color_make(220, 220, 220);
            ad.width = 2;
            ad.p1.x = x_avg; ad.p1.y = by1 + 1; ad.p2.x = x_avg; ad.p2.y = by2 - 1;
            lv_draw_line(layer, &ad);
        }

        int32_t xl = map_tps_x(s_snap.ideal_throttle_min_pct, bx1, bw);
        int32_t xr = map_tps_x(s_snap.ideal_throttle_max_pct, bx1, bw);
        if (xr - xl < 14) {
            int32_t m = (xl + xr) / 2;
            xl = m - 7; xr = m + 7;
        }

        lv_draw_line_dsc_t br;
        lv_draw_line_dsc_init(&br);
        br.color = lv_color_make(0, 168, 89);
        br.width = 2;
        /* Colchete superior */
        br.p1.x = xl; br.p1.y = by1 - 2; br.p2.x = xl; br.p2.y = by1 - 6; lv_draw_line(layer, &br);
        br.p1.x = xl; br.p1.y = by1 - 6; br.p2.x = xr; br.p2.y = by1 - 6; lv_draw_line(layer, &br);
        br.p1.x = xr; br.p1.y = by1 - 6; br.p2.x = xr; br.p2.y = by1 - 2; lv_draw_line(layer, &br);
        /* Colchete inferior */
        br.p1.x = xl; br.p1.y = by2 + 2; br.p2.x = xl; br.p2.y = by2 + 6; lv_draw_line(layer, &br);
        br.p1.x = xl; br.p1.y = by2 + 6; br.p2.x = xr; br.p2.y = by2 + 6; lv_draw_line(layer, &br);
        br.p1.x = xr; br.p1.y = by2 + 6; br.p2.x = xr; br.p2.y = by2 + 2; lv_draw_line(layer, &br);
        return;
    }

    int32_t bx1 = coords.x1 + 8;
    int32_t bx2 = bx1 + TPS_BAR_W;
    int32_t by1 = coords.y1 + 4;

    if (s_snap.trip_valid) {
        int32_t y_avg = map_tps_y(s_snap.trip_avg_throttle_pct, by1, TPS_BAR_H);
        lv_draw_line_dsc_t ad;
        lv_draw_line_dsc_init(&ad);
        ad.color = lv_color_make(220, 220, 220);
        ad.width = 2;
        ad.p1.x = bx1 + 1; ad.p1.y = y_avg; ad.p2.x = bx2 - 1; ad.p2.y = y_avg;
        lv_draw_line(layer, &ad);
    }

    int32_t yt = map_tps_y(s_snap.ideal_throttle_max_pct, by1, TPS_BAR_H);
    int32_t yb = map_tps_y(s_snap.ideal_throttle_min_pct, by1, TPS_BAR_H);
    if (yb - yt < 14) {
        int32_t m = (yt + yb) / 2;
        yt = m - 7; yb = m + 7;
    }

    lv_draw_line_dsc_t br;
    lv_draw_line_dsc_init(&br);
    br.color = lv_color_make(0, 168, 89);
    br.width = 2;
    /* Colchete [ */
    br.p1.x = bx1 - 2; br.p1.y = yt; br.p2.x = bx1 - 6; br.p2.y = yt; lv_draw_line(layer, &br);
    br.p1.x = bx1 - 6; br.p1.y = yt; br.p2.x = bx1 - 6; br.p2.y = yb; lv_draw_line(layer, &br);
    br.p1.x = bx1 - 6; br.p1.y = yb; br.p2.x = bx1 - 2; br.p2.y = yb; lv_draw_line(layer, &br);
    /* Colchete ] */
    br.p1.x = bx2 + 2; br.p1.y = yt; br.p2.x = bx2 + 6; br.p2.y = yt; lv_draw_line(layer, &br);
    br.p1.x = bx2 + 6; br.p1.y = yt; br.p2.x = bx2 + 6; br.p2.y = yb; lv_draw_line(layer, &br);
    br.p1.x = bx2 + 6; br.p1.y = yb; br.p2.x = bx2 + 2; br.p2.y = yb; lv_draw_line(layer, &br);
}

void obd_efficiency_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page)
{
    if (parent == NULL) return;
    obd_efficiency_screen_destroy();
    s_nav_cb = on_goto_page;

    lv_obj_set_style_bg_color(parent, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    if (!s_styles_inited) {
        lv_style_init(&s_style_bar_bg);
        lv_style_set_bg_color(&s_style_bar_bg, lv_color_make(48, 48, 48));
        lv_style_set_bg_opa(&s_style_bar_bg, LV_OPA_COVER);
        lv_style_set_border_color(&s_style_bar_bg, lv_color_make(63, 63, 63));
        lv_style_set_border_width(&s_style_bar_bg, 2);
        lv_style_set_radius(&s_style_bar_bg, LV_RADIUS_CIRCLE);

        lv_style_init(&s_style_bar_indic);
        lv_style_set_bg_opa(&s_style_bar_indic, LV_OPA_COVER);
        lv_style_set_radius(&s_style_bar_indic, LV_RADIUS_CIRCLE);
        s_styles_inited = true;
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    s_narrow = (dw < 240);

    s_lbl_cons = lv_label_create(parent);
    lv_label_set_text(s_lbl_cons, "-- km/L");
    lv_obj_set_style_text_font(s_lbl_cons, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_lbl_cons, lv_color_make(89, 89, 89), 0);
    lv_obj_set_pos(s_lbl_cons, 4, s_narrow ? 4 : 5);

    s_pill_delta = lv_obj_create(parent);
    lv_obj_set_size(s_pill_delta, LV_SIZE_CONTENT, 16);
    lv_obj_set_style_radius(s_pill_delta, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_pill_delta, lv_color_make(0, 168, 89), 0);
    lv_obj_set_style_border_width(s_pill_delta, 0, 0);
    lv_obj_set_style_pad_hor(s_pill_delta, 6, 0);
    lv_obj_set_style_pad_ver(s_pill_delta, 1, 0);
    lv_obj_set_scrollable(s_pill_delta, false);
    lv_obj_set_hidden(s_pill_delta, true);

    s_lbl_delta = lv_label_create(s_pill_delta);
    lv_label_set_text(s_lbl_delta, "+0.0");
    lv_obj_set_style_text_font(s_lbl_delta, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_lbl_delta, lv_color_make(0, 0, 0), 0);
    lv_obj_center(s_lbl_delta);

    s_lbl_10s = lv_label_create(parent);
    lv_label_set_text(s_lbl_10s, "10s");
    lv_obj_set_style_text_font(s_lbl_10s, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_lbl_10s, lv_color_make(120, 125, 138), 0);
    if (s_narrow) {
        lv_obj_set_pos(s_lbl_10s, 4, 26);
    } else {
        lv_obj_align_to(s_lbl_10s, s_lbl_cons, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
    }

    s_speed_pill = lv_button_create(parent);
    lv_obj_set_size(s_speed_pill, s_narrow ? 64 : 60, s_narrow ? 20 : 22);
    if (s_narrow) {
        lv_obj_align(s_speed_pill, LV_ALIGN_TOP_RIGHT, -4, 3);
    } else {
        lv_obj_align(s_speed_pill, LV_ALIGN_TOP_MID, 0, 2);
    }
    lv_obj_set_style_radius(s_speed_pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_speed_pill, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_border_color(s_speed_pill, lv_color_make(75, 75, 82), 0);
    lv_obj_set_style_border_width(s_speed_pill, 1, 0);
    lv_obj_set_style_shadow_width(s_speed_pill, 0, 0);
    lv_obj_set_style_pad_all(s_speed_pill, 0, 0);
    lv_obj_add_event_cb(s_speed_pill, speed_click_cb, LV_EVENT_CLICKED, NULL);

    s_lbl_speed = lv_label_create(s_speed_pill);
    lv_label_set_text(s_lbl_speed, "--");
    lv_obj_set_style_text_font(s_lbl_speed, s_narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lbl_speed, lv_color_make(255, 255, 255), 0);
    lv_obj_center(s_lbl_speed);

    s_lbl_trip = lv_label_create(parent);
    lv_label_set_text(s_lbl_trip, "VIAG --");
    lv_obj_set_style_text_font(s_lbl_trip, s_narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lbl_trip, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_lbl_trip, LV_ALIGN_TOP_RIGHT, s_narrow ? -4 : -6, s_narrow ? 26 : 6);

    s_chart_btn = lv_button_create(parent);
    if (s_narrow) {
        lv_obj_set_pos(s_chart_btn, 0, 44);
        lv_obj_set_size(s_chart_btn, dw, 182);
    } else {
        lv_obj_set_pos(s_chart_btn, 0, 28);
        lv_obj_set_size(s_chart_btn, 230, 144);
    }
    lv_obj_set_style_bg_opa(s_chart_btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chart_btn, 0, 0);
    lv_obj_set_style_shadow_width(s_chart_btn, 0, 0);
    lv_obj_set_style_pad_all(s_chart_btn, 0, 0);
    lv_obj_set_scrollable(s_chart_btn, false);
    lv_obj_add_event_cb(s_chart_btn, chart_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_chart_btn, chart_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl_tps_name = lv_label_create(parent);
    lv_label_set_text(lbl_tps_name, "Borboleta");
    lv_obj_set_style_text_font(lbl_tps_name, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(lbl_tps_name, lv_color_make(89, 89, 89), 0);
    if (s_narrow) {
        lv_obj_set_pos(lbl_tps_name, 8, 234);
    } else {
        lv_obj_set_pos(lbl_tps_name, 232, 114);
        lv_obj_set_style_transform_pivot_x(lbl_tps_name, 0, 0);
        lv_obj_set_style_transform_pivot_y(lbl_tps_name, 0, 0);
        lv_obj_set_style_transform_angle(lbl_tps_name, 2700, 0);
    }

    s_bar_tps = lv_bar_create(parent);
    if (s_narrow) {
        lv_obj_set_size(s_bar_tps, dw - 20, 14);
        lv_obj_set_pos(s_bar_tps, 10, 258);
    } else {
        lv_obj_set_size(s_bar_tps, TPS_BAR_W, TPS_BAR_H);
        lv_obj_set_pos(s_bar_tps, TPS_BAR_X, TPS_BAR_Y);
    }
    lv_bar_set_range(s_bar_tps, 0, (int32_t)(TPS_BAR_DISPLAY_MAX * 10.0f));
    lv_obj_add_style(s_bar_tps, &s_style_bar_bg, LV_PART_MAIN);
    lv_obj_add_style(s_bar_tps, &s_style_bar_indic, LV_PART_INDICATOR);
    lv_obj_set_clickable(s_bar_tps, false);

    s_tps_ovl = lv_obj_create(parent);
    if (s_narrow) {
        lv_obj_set_pos(s_tps_ovl, 6, 250);
        lv_obj_set_size(s_tps_ovl, dw - 12, 30);
    } else {
        lv_obj_set_pos(s_tps_ovl, TPS_OVL_X, TPS_OVL_Y);
        lv_obj_set_size(s_tps_ovl, TPS_OVL_W, TPS_OVL_H);
    }
    lv_obj_set_style_bg_opa(s_tps_ovl, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_tps_ovl, 0, 0);
    lv_obj_set_style_pad_all(s_tps_ovl, 0, 0);
    lv_obj_set_scrollable(s_tps_ovl, false);
    lv_obj_set_clickable(s_tps_ovl, false);
    lv_obj_add_event_cb(s_tps_ovl, tps_overlay_draw_cb, LV_EVENT_DRAW_MAIN, NULL);

    s_lbl_ideal = lv_label_create(parent);
    lv_label_set_text(s_lbl_ideal, "IDEAL --");
    lv_obj_set_style_text_font(s_lbl_ideal, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_lbl_ideal, lv_color_make(0, 168, 89), 0);
    if (s_narrow) {
        lv_obj_align(s_lbl_ideal, LV_ALIGN_TOP_RIGHT, -8, 234);
    } else {
        lv_obj_set_pos(s_lbl_ideal, TPS_BAR_X + TPS_BAR_W + 9, TPS_BAR_Y + 60);
    }

    s_lbl_tps_val = lv_label_create(parent);
    lv_label_set_text(s_lbl_tps_val, "--");
    lv_obj_set_width(s_lbl_tps_val, s_narrow ? (dw - 20) : 52);
    lv_obj_set_style_text_align(s_lbl_tps_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_tps_val, s_narrow ? &lv_font_montserrat_14 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lbl_tps_val, lv_color_make(220, 220, 220), 0);
    lv_obj_align_to(s_lbl_tps_val, s_bar_tps, LV_ALIGN_OUT_BOTTOM_MID, 0, s_narrow ? 8 : 4);

    eff_tracker_t def;
    eff_tracker_init(&def);
    s_snap = def.snapshot;
    s_has_snap = false;
}

void obd_efficiency_screen_destroy(void)
{
    s_lbl_cons = NULL;
    s_pill_delta = NULL;
    s_lbl_delta = NULL;
    s_lbl_10s = NULL;
    s_speed_pill = NULL;
    s_lbl_speed = NULL;
    s_lbl_trip = NULL;
    s_chart_btn = NULL;
    s_bar_tps = NULL;
    s_tps_ovl = NULL;
    s_lbl_ideal = NULL;
    s_lbl_tps_val = NULL;
    s_c_cons[0] = '\0';
    s_c_delta[0] = '\0';
    s_c_trip[0] = '\0';
    s_c_speed[0] = '\0';
    s_c_ideal[0] = '\0';
    s_c_tps[0] = '\0';
    s_has_snap = false;
    s_nav_cb = NULL;
    if (s_styles_inited) {
        lv_style_reset(&s_style_bar_bg);
        lv_style_reset(&s_style_bar_indic);
        s_styles_inited = false;
    }
}

void obd_efficiency_screen_update(const eff_snapshot_t *snapshot, float speed_kmh, bool speed_valid)
{
    if (s_chart_btn == NULL || snapshot == NULL) return;
    s_snap = *snapshot;
    s_has_snap = true;

    char buf[24];
    if (speed_valid && isfinite(speed_kmh)) {
        snprintf(buf, sizeof(buf), "%d km/h", (int)roundf(speed_kmh < 0 ? 0 : speed_kmh));
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    set_lbl(s_lbl_speed, s_c_speed, sizeof(s_c_speed), buf);

    if (s_snap.live_valid) {
        uint8_t r = 0, g = 168, b = 89;
        obd_color_delta_rgb(s_snap.delta_kml, &r, &g, &b);
        snprintf(buf, sizeof(buf), "%.1f km/L", s_snap.kml_10s);
        lv_obj_set_style_text_color(s_lbl_cons, lv_color_make(r, g, b), 0);
        set_lbl(s_lbl_cons, s_c_cons, sizeof(s_c_cons), buf);
        snprintf(buf, sizeof(buf), "%+.1f", s_snap.delta_kml);
        lv_obj_set_style_bg_color(s_pill_delta, lv_color_make(r, g, b), 0);
        set_lbl(s_lbl_delta, s_c_delta, sizeof(s_c_delta), buf);
        lv_obj_set_hidden(s_pill_delta, false);
        if (s_narrow) {
            lv_obj_set_pos(s_pill_delta, 4, 24);
            lv_obj_align_to(s_lbl_10s, s_pill_delta, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
        } else {
            lv_obj_align_to(s_pill_delta, s_lbl_cons, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
            lv_obj_align_to(s_lbl_10s, s_pill_delta, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
        }
    } else {
        lv_obj_set_style_text_color(s_lbl_cons, lv_color_make(89, 89, 89), 0);
        set_lbl(s_lbl_cons, s_c_cons, sizeof(s_c_cons), "-- km/L");
        lv_obj_set_hidden(s_pill_delta, true);
        if (s_narrow) {
            lv_obj_set_pos(s_lbl_10s, 4, 26);
        } else {
            lv_obj_align_to(s_lbl_10s, s_lbl_cons, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
        }
    }

    if (s_snap.trip_valid) {
        snprintf(buf, sizeof(buf), "VIAG %.1f", s_snap.trip_avg_kml);
        lv_obj_set_style_text_color(s_lbl_trip, lv_color_make(180, 190, 220), 0);
    } else {
        snprintf(buf, sizeof(buf), "VIAG --");
        lv_obj_set_style_text_color(s_lbl_trip, lv_color_make(89, 89, 89), 0);
    }
    set_lbl(s_lbl_trip, s_c_trip, sizeof(s_c_trip), buf);

    if (s_snap.throttle_valid) {
        uint8_t r = 0, g = 168, b = 89;
        obd_color_throttle_rgb(s_snap.throttle_pct, s_snap.ideal_throttle_max_pct, &r, &g, &b);
        lv_obj_set_style_bg_color(s_bar_tps, lv_color_make(r, g, b), LV_PART_INDICATOR);
        lv_bar_set_value(s_bar_tps, (int32_t)lroundf(clampf_l(s_snap.throttle_pct, 0.0f, TPS_BAR_DISPLAY_MAX) * 10.0f), LV_ANIM_OFF);
        snprintf(buf, sizeof(buf), "%.0f%%", s_snap.throttle_pct);
    } else {
        lv_obj_set_style_bg_color(s_bar_tps, lv_color_make(48, 48, 48), LV_PART_INDICATOR);
        lv_bar_set_value(s_bar_tps, 0, LV_ANIM_OFF);
        snprintf(buf, sizeof(buf), "--");
    }
    set_lbl(s_lbl_tps_val, s_c_tps, sizeof(s_c_tps), buf);

    snprintf(buf, sizeof(buf), "IDEAL %.0f%%", s_snap.ideal_throttle_pct);
    set_lbl(s_lbl_ideal, s_c_ideal, sizeof(s_c_ideal), buf);

    lv_obj_invalidate(s_chart_btn);
    if (s_tps_ovl != NULL) lv_obj_invalidate(s_tps_ovl);
}

#else
void obd_efficiency_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page)
{
    (void)parent; (void)on_goto_page;
}
void obd_efficiency_screen_destroy(void) {}
void obd_efficiency_screen_update(const eff_snapshot_t *snapshot, float speed_kmh, bool speed_valid)
{
    (void)snapshot; (void)speed_kmh; (void)speed_valid;
}
#endif
