#include "trackpad_screens.h"

#include <stdio.h>
#include <string.h>

static void set_label_dirty(lv_obj_t *lbl, char *cache, size_t sz, const char *txt)
{
    if (lbl == NULL || txt == NULL) {
        return;
    }
    if (strcmp(cache, txt) != 0) {
        snprintf(cache, sz, "%s", txt);
        lv_label_set_text(lbl, cache);
    }
}

static int32_t current_disp_w(void)
{
    lv_display_t *d = lv_display_get_default();
    int32_t w = (d != NULL) ? lv_display_get_horizontal_resolution(d) : 320;
    return (w > 0) ? w : 320;
}

static int32_t current_disp_h(void)
{
    lv_display_t *d = lv_display_get_default();
    int32_t h = (d != NULL) ? lv_display_get_vertical_resolution(d) : 172;
    return (h > 0) ? h : 172;
}

static void pad_draw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (ctx == NULL || obj == NULL || layer == NULL) {
        return;
    }

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    lv_area_t clip = layer->_clip_area;

    int32_t esw = trackpad_engine_edge_scroll_width(current_disp_w(), ctx->cfg.edge_scroll);
    int32_t grid_right = (esw > 0) ? (coords.x2 - esw - 6) : (coords.x2 - 10);

    /* Micro-grade de pontos sutil (#232532, passo 12px) com culling pela clip area */
    int32_t x_first = coords.x1 + 10;
    if (clip.x1 - 1 > x_first) {
        x_first += ((clip.x1 - 1 - x_first) / 12) * 12;
    }
    int32_t y_first = coords.y1 + 10;
    if (clip.y1 - 1 > y_first) {
        y_first += ((clip.y1 - 1 - y_first) / 12) * 12;
    }
    int32_t x_last = (clip.x2 < grid_right) ? clip.x2 : grid_right;
    int32_t y_last = (clip.y2 < coords.y2 - 10) ? clip.y2 : (coords.y2 - 10);

    if (x_first <= x_last && y_first <= y_last) {
        lv_draw_rect_dsc_t dot_dsc;
        lv_draw_rect_dsc_init(&dot_dsc);
        dot_dsc.bg_color = lv_color_make(35, 37, 50);
        dot_dsc.bg_opa = LV_OPA_COVER;
        dot_dsc.border_width = 0;
        dot_dsc.radius = 0;

        for (int32_t y = y_first; y <= y_last; y += 12) {
            for (int32_t x = x_first; x <= x_last; x += 12) {
                lv_area_t dot = {x, y, x + 1, y + 1};
                lv_draw_rect(layer, &dot_dsc, &dot);
            }
        }
    }

    /* Faixa lateral direita de Edge Scroll (1 dedo) */
    int32_t sx1 = coords.x2 - esw + 1;
    if (esw > 0 && clip.x2 >= sx1) {
        lv_draw_rect_dsc_t strip_dsc;
        lv_draw_rect_dsc_init(&strip_dsc);
        strip_dsc.bg_color = ctx->edge_scroll_active
                                 ? lv_color_make(16, 46, 56)
                                 : lv_color_make(24, 28, 40);
        strip_dsc.bg_opa = LV_OPA_COVER;
        strip_dsc.border_width = 0;
        strip_dsc.radius = 6;
        lv_area_t strip = {sx1, coords.y1 + 2, coords.x2 - 2, coords.y2 - 2};
        lv_draw_rect(layer, &strip_dsc, &strip);

        lv_draw_rect_dsc_t div_dsc;
        lv_draw_rect_dsc_init(&div_dsc);
        div_dsc.bg_color = ctx->edge_scroll_active
                               ? lv_color_make(0, 195, 165)
                               : lv_color_make(50, 56, 78);
        div_dsc.bg_opa = LV_OPA_COVER;
        div_dsc.border_width = 0;
        div_dsc.radius = 0;
        lv_area_t div = {sx1, coords.y1 + 6, sx1, coords.y2 - 6};
        lv_draw_rect(layer, &div_dsc, &div);

        int32_t cx = (sx1 + coords.x2 - 2) / 2;
        lv_draw_rect_dsc_t tick_dsc;
        lv_draw_rect_dsc_init(&tick_dsc);
        tick_dsc.bg_color = ctx->edge_scroll_active
                                ? lv_color_make(0, 210, 180)
                                : lv_color_make(68, 76, 102);
        tick_dsc.bg_opa = LV_OPA_COVER;
        tick_dsc.border_width = 0;
        tick_dsc.radius = 1;
        for (int32_t y = coords.y1 + 18; y <= coords.y2 - 18; y += 16) {
            if (y + 1 < clip.y1 || y > clip.y2) {
                continue;
            }
            lv_area_t tk = {cx - 3, y, cx + 3, y + 1};
            lv_draw_rect(layer, &tick_dsc, &tk);
        }
    }
}

static void on_exit_btn_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx != NULL && ctx->api != NULL && ctx->api->request_exit_to_launcher != NULL) {
        ctx->api->request_exit_to_launcher();
    }
}

static void on_pin_btn_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    ctx->cfg.pin_bars = !ctx->cfg.pin_bars;
    (void)trackpad_storage_save_config(&ctx->cfg);
    trackpad_screen_sync_cfg(ctx);
}

static void on_settings_btn_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    trackpad_engine_notify_bar_interaction(&ctx->engine, TRACKPAD_EDGE_TOP, lv_tick_get());
    if (ctx->api != NULL && ctx->api->open_app_settings != NULL) {
        ctx->api->open_app_settings();
    }
}

static void handle_mouse_btn_event(lv_event_t *e, uint8_t mask)
{
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) {
        trackpad_engine_set_bar_button(&ctx->engine, mask, true, now);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        trackpad_engine_set_bar_button(&ctx->engine, mask, false, now);
    }
}

static void on_left_btn_evt(lv_event_t *e) { handle_mouse_btn_event(e, TRACKPAD_BTN_LEFT); }
static void on_mid_btn_evt(lv_event_t *e) { handle_mouse_btn_event(e, TRACKPAD_BTN_MIDDLE); }
static void on_right_btn_evt(lv_event_t *e) { handle_mouse_btn_event(e, TRACKPAD_BTN_RIGHT); }

static void update_ble_status_ui(app_trackpad_ctx_t *ctx, int32_t disp_w)
{
    if (ctx == NULL || ctx->ble_dot == NULL || ctx->ble_lbl == NULL) {
        return;
    }
    bool narrow = (disp_w < 240);
    ble_hid_mouse_state_t st = ble_service_hid_mouse_get_state();
    ctx->ble_state = st;

    lv_color_t dot_col = lv_color_make(89, 89, 89);
    const char *txt = narrow ? LV_SYMBOL_BLUETOOTH : (LV_SYMBOL_BLUETOOTH " Off");
    if (st == BLE_HID_MOUSE_CONNECTED) {
        dot_col = lv_color_make(0, 168, 89);
        txt = narrow ? LV_SYMBOL_BLUETOOTH : (LV_SYMBOL_BLUETOOTH " Conectado");
    } else if (st == BLE_HID_MOUSE_PAIRING) {
        dot_col = lv_color_make(255, 200, 0);
        txt = narrow ? LV_SYMBOL_BLUETOOTH : (LV_SYMBOL_BLUETOOTH " Pareando");
    } else if (st == BLE_HID_MOUSE_ADVERTISING) {
        dot_col = lv_color_make(255, 200, 0);
        txt = narrow ? LV_SYMBOL_BLUETOOTH : (LV_SYMBOL_BLUETOOTH " Aguard.");
    }

    if (st != ctx->rendered_ble_state || strcmp(ctx->ble_lbl_cache, txt) != 0) {
        lv_obj_set_style_bg_color(ctx->ble_dot, dot_col, 0);
        set_label_dirty(ctx->ble_lbl, ctx->ble_lbl_cache, sizeof(ctx->ble_lbl_cache), txt);
        ctx->rendered_ble_state = st;
    }
}

static void update_pin_btn_ui(app_trackpad_ctx_t *ctx)
{
    if (ctx == NULL || ctx->btn_pin == NULL) {
        return;
    }
    if (ctx->cfg.pin_bars != ctx->rendered_pin_state) {
        lv_obj_set_style_bg_color(ctx->btn_pin,
                                  ctx->cfg.pin_bars ? lv_color_make(0, 86, 165) : lv_color_make(35, 35, 48),
                                  0);
        lv_obj_set_style_border_color(ctx->btn_pin,
                                      ctx->cfg.pin_bars ? lv_color_make(0, 140, 255) : lv_color_make(60, 60, 80),
                                      0);
        ctx->rendered_pin_state = ctx->cfg.pin_bars;
    }
}

static void apply_pad_geometry(app_trackpad_ctx_t *ctx, int32_t disp_w, int32_t disp_h)
{
    if (ctx == NULL || ctx->pad_card == NULL) {
        return;
    }
    if (ctx->cfg.pin_bars) {
        int32_t h = disp_h - TRACKPAD_TOP_BAR_HEIGHT - TRACKPAD_BOTTOM_BAR_HEIGHT - 4;
        if (h < 20) h = 20;
        lv_obj_set_pos(ctx->pad_card, 2, TRACKPAD_TOP_BAR_HEIGHT + 2);
        lv_obj_set_size(ctx->pad_card, disp_w - 4, h);
    } else {
        lv_obj_set_pos(ctx->pad_card, 2, 2);
        lv_obj_set_size(ctx->pad_card, disp_w - 4, disp_h - 4);
    }
    ctx->prev_pinned_layout = ctx->cfg.pin_bars;
}

static void update_progress_line(lv_obj_t *line, int32_t disp_w, float progress)
{
    if (line == NULL) {
        return;
    }
    if (progress <= 0.0f) {
        if (!lv_obj_is_hidden(line)) {
            lv_obj_set_hidden(line, true);
        }
        return;
    }
    if (progress > 1.0f) progress = 1.0f;
    int32_t w = (int32_t)((float)disp_w * progress);
    if (w < 4) w = 4;
    lv_obj_set_width(line, w);
    lv_obj_set_x(line, (disp_w - w) / 2);
    if (lv_obj_is_hidden(line)) {
        lv_obj_set_hidden(line, false);
    }
}

static void update_touch_halo_ui(app_trackpad_ctx_t *ctx, uint32_t now)
{
    if (ctx == NULL || ctx->pad_card == NULL) {
        return;
    }

    lv_area_t coords;
    lv_obj_get_coords(ctx->pad_card, &coords);
    if (coords.x2 <= coords.x1 || coords.y2 <= coords.y1) {
        return;
    }

    bool edge_changed = (ctx->rendered_edge_scroll != ctx->edge_scroll_active);
    if (edge_changed) {
        ctx->rendered_edge_scroll = ctx->edge_scroll_active;
        int32_t esw = trackpad_engine_edge_scroll_width(ctx->engine.cfg.disp_w, ctx->cfg.edge_scroll);
        if (esw > 0) {
            lv_area_t strip_area = {
                .x1 = coords.x2 - esw + 1,
                .y1 = coords.y1 + 2,
                .x2 = coords.x2 - 2,
                .y2 = coords.y2 - 2,
            };
            lv_obj_invalidate_area(ctx->pad_card, &strip_area);
        }
    }

    if (ctx->touch_halo == NULL || ctx->touch_core == NULL) {
        return;
    }

    if (!ctx->touch_active) {
        if (ctx->rendered_touch_active) {
            lv_obj_set_hidden(ctx->touch_halo, true);
            ctx->rendered_touch_active = false;
        }
        return;
    }

    int32_t hr = ctx->two_finger_active ? 18 : 14;
    bool mode_changed = !ctx->rendered_touch_active ||
                        (ctx->rendered_two_finger != ctx->two_finger_active) ||
                        edge_changed;
    if (mode_changed) {
        lv_obj_set_size(ctx->touch_halo, hr * 2, hr * 2);
        lv_obj_set_style_bg_color(ctx->touch_halo,
                                  ctx->edge_scroll_active ? lv_color_make(0, 155, 135)
                                                          : lv_color_make(0, 86, 165),
                                  0);
        lv_obj_set_style_bg_opa(ctx->touch_halo,
                                (ctx->two_finger_active || ctx->edge_scroll_active)
                                    ? LV_OPA_40
                                    : LV_OPA_30,
                                0);
        lv_obj_set_style_border_color(ctx->touch_halo,
                                      ctx->edge_scroll_active ? lv_color_make(0, 210, 180)
                                                              : lv_color_make(0, 120, 220),
                                      0);
        lv_obj_set_style_bg_color(ctx->touch_core,
                                  ctx->edge_scroll_active ? lv_color_make(0, 220, 190)
                                                          : lv_color_make(0, 140, 255),
                                  0);
        lv_obj_center(ctx->touch_core);
        ctx->rendered_two_finger = ctx->two_finger_active;
    }

    int32_t tx = ctx->touch_x;
    int32_t ty = ctx->touch_y;
    if (tx < coords.x1 + 6) tx = coords.x1 + 6;
    if (tx > coords.x2 - 6) tx = coords.x2 - 6;
    if (ty < coords.y1 + 6) ty = coords.y1 + 6;
    if (ty > coords.y2 - 6) ty = coords.y2 - 6;

    int16_t local_x = (int16_t)(tx - (coords.x1 + 1));
    int16_t local_y = (int16_t)(ty - (coords.y1 + 1));

    bool pos_due = !ctx->rendered_touch_active ||
                   mode_changed ||
                   (((uint32_t)(now - ctx->last_halo_update_ms) >= 33U) &&
                    (local_x != ctx->rendered_halo_x || local_y != ctx->rendered_halo_y));
    if (pos_due) {
        lv_obj_set_pos(ctx->touch_halo, local_x - hr, local_y - hr);
        ctx->rendered_halo_x = local_x;
        ctx->rendered_halo_y = local_y;
        ctx->last_halo_update_ms = now;
    }

    if (!ctx->rendered_touch_active) {
        lv_obj_set_hidden(ctx->touch_halo, false);
        ctx->rendered_touch_active = true;
    }
}

static void timer_cb(lv_timer_t *t)
{
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_timer_get_user_data(t);
    if (ctx == NULL || ctx->pad_card == NULL) {
        return;
    }

    int32_t dw = ctx->engine.cfg.disp_w;
    int32_t dh = ctx->engine.cfg.disp_h;
    uint32_t now = lv_tick_get();

    app_multitouch_state_t mt;
    memset(&mt, 0, sizeof(mt));
    if (ctx->api != NULL && ctx->api->get_multitouch != NULL) {
        (void)ctx->api->get_multitouch(&mt);
    }

    trackpad_engine_out_t out;
    trackpad_engine_step(&ctx->engine, &mt, now, &out);

    if (out.has_report) {
        (void)ble_service_hid_mouse_send(out.buttons, out.dx, out.dy, out.wheel);
        ctx->last_dx = out.dx;
        ctx->last_dy = out.dy;
        ctx->last_wheel = out.wheel;
        ctx->last_buttons = out.buttons;
    }

    ctx->touch_active = out.touch_active;
    ctx->touch_x = out.touch_x;
    ctx->touch_y = out.touch_y;
    ctx->prev_touch_x = out.prev_touch_x;
    ctx->prev_touch_y = out.prev_touch_y;
    ctx->two_finger_active = out.two_finger_active;
    ctx->edge_scroll_active = out.edge_scroll_active;

    update_touch_halo_ui(ctx, now);

    if (ctx->prev_pinned_layout != ctx->cfg.pin_bars) {
        apply_pad_geometry(ctx, dw, dh);
    }

    if (ctx->top_bar != NULL && ctx->rendered_top_vis != out.top_bar_visible) {
        lv_obj_set_hidden(ctx->top_bar, !out.top_bar_visible);
        ctx->rendered_top_vis = out.top_bar_visible;
    }
    if (ctx->bottom_bar != NULL && ctx->rendered_bottom_vis != out.bottom_bar_visible) {
        lv_obj_set_hidden(ctx->bottom_bar, !out.bottom_bar_visible);
        ctx->rendered_bottom_vis = out.bottom_bar_visible;
    }

    update_progress_line(ctx->top_progress_line, dw, out.top_hold_progress);
    update_progress_line(ctx->bottom_progress_line, dw, out.bottom_hold_progress);
    update_ble_status_ui(ctx, dw);
    update_pin_btn_ui(ctx);

#ifdef PC_SIMULATOR
    if (ctx->hud_lbl != NULL) {
        char buf[48];
        snprintf(buf, sizeof(buf), "dx:%ld dy:%ld wh:%ld bt:%u",
                 (long)ctx->last_dx, (long)ctx->last_dy,
                 (long)ctx->last_wheel, (unsigned)ctx->last_buttons);
        set_label_dirty(ctx->hud_lbl, ctx->hud_cache, sizeof(ctx->hud_cache), buf);
    }
#endif
}

static lv_obj_t *make_bar_btn(lv_obj_t *parent, lv_style_t *style, int32_t w, int32_t h,
                              const char *txt, lv_event_cb_t cb, lv_event_code_t code,
                              app_trackpad_ctx_t *ctx)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_add_style(btn, style, 0);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_make(0, 86, 165), LV_STATE_PRESSED);
    lv_obj_add_event_cb(btn, cb, code, ctx);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(240, 240, 240), 0);
    lv_obj_center(lbl);
    return btn;
}

void trackpad_screen_relayout(app_trackpad_ctx_t *ctx, int32_t disp_w, int32_t disp_h)
{
    if (ctx == NULL || ctx->pad_card == NULL) {
        return;
    }
    if (disp_w < 64) disp_w = 320;
    if (disp_h < 64) disp_h = 172;
    bool narrow = (disp_w < 240);

    trackpad_engine_cfg_t ecfg = ctx->engine.cfg;
    ecfg.disp_w = disp_w;
    ecfg.disp_h = disp_h;
    ecfg.pin_bars = ctx->cfg.pin_bars;
    ecfg.cursor_sens_x10 = ctx->cfg.cursor_sens_x10;
    ecfg.natural_scroll = ctx->cfg.natural_scroll;
    ecfg.edge_scroll = ctx->cfg.edge_scroll;
    ecfg.scroll_speed = ctx->cfg.scroll_speed;
    trackpad_engine_update_cfg(&ctx->engine, &ecfg, lv_tick_get());

    apply_pad_geometry(ctx, disp_w, disp_h);

    if (ctx->top_progress_line != NULL) {
        lv_obj_set_y(ctx->top_progress_line, 0);
    }
    if (ctx->bottom_progress_line != NULL) {
        lv_obj_set_y(ctx->bottom_progress_line, disp_h - 3);
    }

    if (ctx->top_bar != NULL) {
        lv_obj_set_size(ctx->top_bar, disp_w, TRACKPAD_TOP_BAR_HEIGHT);
        lv_obj_set_pos(ctx->top_bar, 0, 0);

        lv_obj_set_size(ctx->btn_exit, narrow ? 28 : 54, 22);
        lv_obj_align(ctx->btn_exit, LV_ALIGN_LEFT_MID, narrow ? 3 : 4, 0);
        lv_obj_t *ex_lbl = lv_obj_get_child(ctx->btn_exit, 0);
        if (ex_lbl != NULL) {
            lv_label_set_text(ex_lbl, narrow ? LV_SYMBOL_LEFT : (LV_SYMBOL_LEFT " Sair"));
        }

        lv_obj_set_size(ctx->btn_settings, narrow ? 26 : 30, 22);
        lv_obj_align(ctx->btn_settings, LV_ALIGN_RIGHT_MID, narrow ? -3 : -4, 0);

        lv_obj_set_size(ctx->btn_pin, narrow ? 26 : 44, 22);
        lv_obj_align(ctx->btn_pin, LV_ALIGN_RIGHT_MID, narrow ? -32 : -38, 0);
        lv_obj_t *pin_lbl = lv_obj_get_child(ctx->btn_pin, 0);
        if (pin_lbl != NULL) {
            lv_label_set_text(pin_lbl, narrow ? LV_SYMBOL_BARS : (LV_SYMBOL_BARS " Fix"));
        }

        int32_t center_off = narrow ? -10 : -14;
        lv_obj_align(ctx->ble_lbl, LV_ALIGN_CENTER, center_off + 6, 0);
        lv_obj_align(ctx->ble_dot, LV_ALIGN_CENTER, narrow ? (center_off - 10) : (center_off - 40), 0);
        ctx->ble_lbl_cache[0] = '\0';
        update_ble_status_ui(ctx, disp_w);
    }

    if (ctx->bottom_bar != NULL) {
        lv_obj_set_size(ctx->bottom_bar, disp_w, TRACKPAD_BOTTOM_BAR_HEIGHT);
        lv_obj_set_pos(ctx->bottom_bar, 0, disp_h - TRACKPAD_BOTTOM_BAR_HEIGHT);

        int32_t gap = 4;
        int32_t pad_h = 4;
        int32_t avail = disp_w - (pad_h * 2) - (gap * 2);
        int32_t mid_w = avail / 5;
        if (mid_w < 30) mid_w = 30;
        int32_t side_w = (avail - mid_w) / 2;
        if (side_w < 40) side_w = 40;

        lv_obj_set_size(ctx->btn_left, side_w, 22);
        lv_obj_align(ctx->btn_left, LV_ALIGN_LEFT_MID, pad_h, 0);
        lv_obj_set_size(ctx->btn_middle, mid_w, 22);
        lv_obj_align(ctx->btn_middle, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_size(ctx->btn_right, side_w, 22);
        lv_obj_align(ctx->btn_right, LV_ALIGN_RIGHT_MID, -pad_h, 0);
    }

    lv_obj_invalidate(ctx->pad_card);
}

void trackpad_screen_sync_cfg(app_trackpad_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    trackpad_engine_cfg_t ecfg = ctx->engine.cfg;
    ecfg.pin_bars = ctx->cfg.pin_bars;
    ecfg.cursor_sens_x10 = ctx->cfg.cursor_sens_x10;
    ecfg.natural_scroll = ctx->cfg.natural_scroll;
    ecfg.edge_scroll = ctx->cfg.edge_scroll;
    ecfg.scroll_speed = ctx->cfg.scroll_speed;
    trackpad_engine_update_cfg(&ctx->engine, &ecfg, lv_tick_get());
    update_pin_btn_ui(ctx);
    if (ctx->pad_card != NULL) {
        apply_pad_geometry(ctx, ecfg.disp_w, ecfg.disp_h);
        lv_obj_invalidate(ctx->pad_card);
    }
}

void trackpad_screen_create(app_trackpad_ctx_t *ctx, lv_obj_t *parent)
{
    if (ctx == NULL || parent == NULL) {
        return;
    }
    int32_t dw = current_disp_w();
    int32_t dh = current_disp_h();

    lv_obj_set_style_bg_color(parent, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    if (!ctx->styles_inited) {
        lv_style_init(&ctx->style_bar_btn);
        lv_style_set_bg_color(&ctx->style_bar_btn, lv_color_make(35, 35, 48));
        lv_style_set_bg_opa(&ctx->style_bar_btn, LV_OPA_COVER);
        lv_style_set_border_color(&ctx->style_bar_btn, lv_color_make(60, 60, 80));
        lv_style_set_border_width(&ctx->style_bar_btn, 1);
        lv_style_set_radius(&ctx->style_bar_btn, 5);
        lv_style_set_shadow_width(&ctx->style_bar_btn, 0);
        lv_style_set_pad_all(&ctx->style_bar_btn, 0);
        ctx->styles_inited = true;
    }

    /* Superficie principal do trackpad */
    ctx->pad_card = lv_obj_create(parent);
    lv_obj_set_style_bg_color(ctx->pad_card, lv_color_make(18, 18, 24), 0);
    lv_obj_set_style_bg_opa(ctx->pad_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ctx->pad_card, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(ctx->pad_card, 1, 0);
    lv_obj_set_style_radius(ctx->pad_card, 8, 0);
    lv_obj_set_style_pad_all(ctx->pad_card, 0, 0);
    lv_obj_set_scrollable(ctx->pad_card, false);
    lv_obj_add_event_cb(ctx->pad_card, pad_draw_cb, LV_EVENT_DRAW_MAIN, ctx);

    /* Indicador leve de toque (move apenas o dirty rect ~30x30 em vez de invalidar todo o pad) */
    ctx->touch_halo = lv_obj_create(ctx->pad_card);
    lv_obj_set_clickable(ctx->touch_halo, false);
    lv_obj_set_scrollable(ctx->touch_halo, false);
    lv_obj_set_size(ctx->touch_halo, 28, 28);
    lv_obj_set_style_radius(ctx->touch_halo, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ctx->touch_halo, lv_color_make(0, 86, 165), 0);
    lv_obj_set_style_bg_opa(ctx->touch_halo, LV_OPA_30, 0);
    lv_obj_set_style_border_color(ctx->touch_halo, lv_color_make(0, 120, 220), 0);
    lv_obj_set_style_border_width(ctx->touch_halo, 1, 0);
    lv_obj_set_style_border_opa(ctx->touch_halo, LV_OPA_70, 0);
    lv_obj_set_style_pad_all(ctx->touch_halo, 0, 0);
    lv_obj_set_hidden(ctx->touch_halo, true);

    ctx->touch_core = lv_obj_create(ctx->touch_halo);
    lv_obj_set_clickable(ctx->touch_core, false);
    lv_obj_set_size(ctx->touch_core, 8, 8);
    lv_obj_set_style_radius(ctx->touch_core, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ctx->touch_core, lv_color_make(0, 140, 255), 0);
    lv_obj_set_style_bg_opa(ctx->touch_core, LV_OPA_90, 0);
    lv_obj_set_style_border_width(ctx->touch_core, 0, 0);
    lv_obj_center(ctx->touch_core);

    ctx->rendered_touch_active = false;
    ctx->rendered_two_finger = false;
    ctx->rendered_edge_scroll = false;
    ctx->rendered_halo_x = -1;
    ctx->rendered_halo_y = -1;
    ctx->last_halo_update_ms = 0;

#ifdef PC_SIMULATOR
    ctx->hud_lbl = lv_label_create(ctx->pad_card);
    lv_label_set_text(ctx->hud_lbl, "dx:0 dy:0 wh:0 bt:0");
    lv_obj_set_style_text_font(ctx->hud_lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(ctx->hud_lbl, lv_color_make(100, 112, 138), 0);
    lv_obj_align(ctx->hud_lbl, LV_ALIGN_BOTTOM_LEFT, 6, -4);
#endif

    /* Linhas finas de progresso nas bordas (0.3s -> 1.5s) */
    ctx->top_progress_line = lv_obj_create(parent);
    lv_obj_set_size(ctx->top_progress_line, 4, 3);
    lv_obj_set_pos(ctx->top_progress_line, dw / 2, 0);
    lv_obj_set_style_bg_color(ctx->top_progress_line, lv_color_make(0, 120, 255), 0);
    lv_obj_set_style_bg_opa(ctx->top_progress_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->top_progress_line, 0, 0);
    lv_obj_set_style_radius(ctx->top_progress_line, 1, 0);
    lv_obj_set_hidden(ctx->top_progress_line, true);

    ctx->bottom_progress_line = lv_obj_create(parent);
    lv_obj_set_size(ctx->bottom_progress_line, 4, 3);
    lv_obj_set_pos(ctx->bottom_progress_line, dw / 2, dh - 3);
    lv_obj_set_style_bg_color(ctx->bottom_progress_line, lv_color_make(0, 120, 255), 0);
    lv_obj_set_style_bg_opa(ctx->bottom_progress_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->bottom_progress_line, 0, 0);
    lv_obj_set_style_radius(ctx->bottom_progress_line, 1, 0);
    lv_obj_set_hidden(ctx->bottom_progress_line, true);

    /* Barra superior */
    ctx->top_bar = lv_obj_create(parent);
    lv_obj_set_style_bg_color(ctx->top_bar, lv_color_make(30, 32, 44), 0);
    lv_obj_set_style_bg_opa(ctx->top_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ctx->top_bar, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(ctx->top_bar, 1, 0);
    lv_obj_set_style_border_side(ctx->top_bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_radius(ctx->top_bar, 0, 0);
    lv_obj_set_style_pad_all(ctx->top_bar, 0, 0);
    lv_obj_set_scrollable(ctx->top_bar, false);

    ctx->btn_exit = make_bar_btn(ctx->top_bar, &ctx->style_bar_btn, 54, 22,
                                 LV_SYMBOL_LEFT " Sair", on_exit_btn_click, LV_EVENT_CLICKED, ctx);
    ctx->ble_dot = lv_obj_create(ctx->top_bar);
    lv_obj_set_size(ctx->ble_dot, 7, 7);
    lv_obj_set_style_bg_color(ctx->ble_dot, lv_color_make(255, 200, 0), 0);
    lv_obj_set_style_bg_opa(ctx->ble_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->ble_dot, 0, 0);
    lv_obj_set_style_radius(ctx->ble_dot, LV_RADIUS_CIRCLE, 0);

    ctx->ble_lbl = lv_label_create(ctx->top_bar);
    lv_obj_set_style_text_font(ctx->ble_lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(ctx->ble_lbl, lv_color_make(240, 240, 240), 0);
    lv_label_set_text(ctx->ble_lbl, LV_SYMBOL_BLUETOOTH);

    ctx->btn_pin = make_bar_btn(ctx->top_bar, &ctx->style_bar_btn, 44, 22,
                                LV_SYMBOL_BARS " Fix", on_pin_btn_click, LV_EVENT_CLICKED, ctx);
    ctx->btn_settings = make_bar_btn(ctx->top_bar, &ctx->style_bar_btn, 30, 22,
                                     LV_SYMBOL_SETTINGS, on_settings_btn_click, LV_EVENT_CLICKED, ctx);

    /* Barra inferior: [ESQ] [MEIO] [DIR] */
    ctx->bottom_bar = lv_obj_create(parent);
    lv_obj_set_style_bg_color(ctx->bottom_bar, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_bg_opa(ctx->bottom_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ctx->bottom_bar, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(ctx->bottom_bar, 1, 0);
    lv_obj_set_style_border_side(ctx->bottom_bar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_radius(ctx->bottom_bar, 0, 0);
    lv_obj_set_style_pad_all(ctx->bottom_bar, 0, 0);
    lv_obj_set_scrollable(ctx->bottom_bar, false);

    ctx->btn_left = make_bar_btn(ctx->bottom_bar, &ctx->style_bar_btn, 110, 22,
                                 "ESQ", on_left_btn_evt, LV_EVENT_ALL, ctx);
    ctx->btn_middle = make_bar_btn(ctx->bottom_bar, &ctx->style_bar_btn, 60, 22,
                                   "MEIO", on_mid_btn_evt, LV_EVENT_ALL, ctx);
    ctx->btn_right = make_bar_btn(ctx->bottom_bar, &ctx->style_bar_btn, 110, 22,
                                  "DIR", on_right_btn_evt, LV_EVENT_ALL, ctx);

    ctx->rendered_ble_state = BLE_HID_MOUSE_OFF;
    ctx->rendered_pin_state = !ctx->cfg.pin_bars;
    ctx->rendered_top_vis = ctx->cfg.pin_bars;
    ctx->rendered_bottom_vis = ctx->cfg.pin_bars;
    lv_obj_set_hidden(ctx->top_bar, !ctx->cfg.pin_bars);
    lv_obj_set_hidden(ctx->bottom_bar, !ctx->cfg.pin_bars);

    trackpad_screen_relayout(ctx, dw, dh);
    update_pin_btn_ui(ctx);

    if (ctx->timer == NULL) {
        ctx->timer = lv_timer_create(timer_cb, 10, ctx);
    }
}

void trackpad_screen_destroy(app_trackpad_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (ctx->timer != NULL) {
        lv_timer_del(ctx->timer);
        ctx->timer = NULL;
    }
    if (ctx->styles_inited) {
        lv_style_reset(&ctx->style_bar_btn);
        ctx->styles_inited = false;
    }
    ctx->pad_card = NULL;
    ctx->touch_halo = NULL;
    ctx->touch_core = NULL;
    ctx->top_bar = NULL;
    ctx->bottom_bar = NULL;
    ctx->top_progress_line = NULL;
    ctx->bottom_progress_line = NULL;
    ctx->btn_exit = NULL;
    ctx->ble_dot = NULL;
    ctx->ble_lbl = NULL;
    ctx->btn_pin = NULL;
    ctx->btn_settings = NULL;
    ctx->btn_left = NULL;
    ctx->btn_middle = NULL;
    ctx->btn_right = NULL;
    ctx->hud_lbl = NULL;
}
