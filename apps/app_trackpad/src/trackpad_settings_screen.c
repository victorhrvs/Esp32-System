#include "trackpad_screens.h"
#include "ui_flex_list.h"

#include <stdio.h>
#include <string.h>

static const char *orient_label(app_orientation_t o)
{
    switch (o) {
        case APP_ORIENTATION_PORTRAIT_0:   return "Vert 0";
        case APP_ORIENTATION_PORTRAIT_180: return "Vert 180";
        case APP_ORIENTATION_LANDSCAPE:    return "Horiz";
        default:                           return "Sistema";
    }
}

static void refresh_orient_label(app_trackpad_ctx_t *ctx)
{
    if (ctx != NULL && ctx->lbl_orient_val != NULL) {
        lv_label_set_text(ctx->lbl_orient_val, orient_label(ctx->cfg.orientation));
    }
}

static void refresh_sens_label(app_trackpad_ctx_t *ctx)
{
    if (ctx != NULL && ctx->lbl_sens_val != NULL) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u.%ux",
                 (unsigned)(ctx->cfg.cursor_sens_x10 / 10U),
                 (unsigned)(ctx->cfg.cursor_sens_x10 % 10U));
        lv_label_set_text(ctx->lbl_sens_val, buf);
    }
}

static void refresh_scroll_spd_label(app_trackpad_ctx_t *ctx)
{
    if (ctx != NULL && ctx->lbl_scroll_spd_val != NULL) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%u", (unsigned)ctx->cfg.scroll_speed);
        lv_label_set_text(ctx->lbl_scroll_spd_val, buf);
    }
}

static void save_and_sync(app_trackpad_ctx_t *ctx)
{
    (void)trackpad_storage_save_config(&ctx->cfg);
    trackpad_screen_sync_cfg(ctx);
}

static void on_orient_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    app_orientation_t next = APP_ORIENTATION_SYSTEM;
    if (ctx->cfg.orientation == APP_ORIENTATION_SYSTEM) {
        next = APP_ORIENTATION_PORTRAIT_0;
    } else if (ctx->cfg.orientation == APP_ORIENTATION_PORTRAIT_0) {
        next = APP_ORIENTATION_PORTRAIT_180;
    } else if (ctx->cfg.orientation == APP_ORIENTATION_PORTRAIT_180) {
        next = APP_ORIENTATION_LANDSCAPE;
    } else {
        next = APP_ORIENTATION_SYSTEM;
    }
    ctx->cfg.orientation = next;
    (void)trackpad_storage_save_config(&ctx->cfg);
    refresh_orient_label(ctx);
    if (ctx->api != NULL && ctx->api->set_display_orientation != NULL) {
        ctx->api->set_display_orientation(next);
    }
}

static void on_pin_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    if (ctx == NULL || sw == NULL) {
        return;
    }
    ctx->cfg.pin_bars = lv_obj_has_state(sw, LV_STATE_CHECKED);
    save_and_sync(ctx);
}

static void on_sens_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sl = (lv_obj_t *)lv_event_get_target(e);
    if (ctx == NULL || sl == NULL) {
        return;
    }
    ctx->cfg.cursor_sens_x10 = trackpad_storage_clamp_sens((int)lv_slider_get_value(sl));
    refresh_sens_label(ctx);
    save_and_sync(ctx);
}

static void on_edge_scroll_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    if (ctx == NULL || sw == NULL) {
        return;
    }
    ctx->cfg.edge_scroll = lv_obj_has_state(sw, LV_STATE_CHECKED);
    save_and_sync(ctx);
}

static void on_nat_scroll_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    if (ctx == NULL || sw == NULL) {
        return;
    }
    ctx->cfg.natural_scroll = lv_obj_has_state(sw, LV_STATE_CHECKED);
    save_and_sync(ctx);
}

static void on_scroll_spd_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sl = (lv_obj_t *)lv_event_get_target(e);
    if (ctx == NULL || sl == NULL) {
        return;
    }
    ctx->cfg.scroll_speed = trackpad_storage_clamp_scroll_speed((int)lv_slider_get_value(sl));
    refresh_scroll_spd_label(ctx);
    save_and_sync(ctx);
}

static void on_pair_new_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    (void)ble_service_hid_mouse_pair_new();
    if (ctx->lbl_pair_status != NULL) {
        lv_label_set_text(ctx->lbl_pair_status, "Pareando...");
    }
}

static void close_confirm_msgbox(app_trackpad_ctx_t *ctx)
{
    if (ctx != NULL && ctx->confirm_msgbox != NULL) {
        lv_msgbox_close(ctx->confirm_msgbox);
        ctx->confirm_msgbox = NULL;
    }
}

static void on_forget_confirm_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) {
        return;
    }
    ble_peer_addr_t peers[TRACKPAD_MAX_PEERS];
    int count = trackpad_storage_load_peers(peers, TRACKPAD_MAX_PEERS);
    (void)ble_service_hid_mouse_forget_peers(peers, count);
    (void)trackpad_storage_clear_peers();
    close_confirm_msgbox(ctx);
    if (ctx->lbl_pair_status != NULL) {
        lv_label_set_text(ctx->lbl_pair_status, "Esquecidos");
    }
}

static void on_forget_cancel_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    close_confirm_msgbox(ctx);
}

static void on_confirm_box_delete_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
        if (ctx != NULL && (lv_obj_t *)lv_event_get_target(e) == ctx->confirm_msgbox) {
            ctx->confirm_msgbox = NULL;
        }
    }
}

static void on_forget_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_trackpad_ctx_t *ctx = (app_trackpad_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL || ctx->confirm_msgbox != NULL) {
        return;
    }
    bool narrow = false;
    lv_display_t *disp = lv_display_get_default();
    if (disp != NULL && lv_display_get_horizontal_resolution(disp) < 240) {
        narrow = true;
    }
    lv_obj_t *mb = lv_msgbox_create(NULL);
    lv_obj_add_event_cb(mb, on_confirm_box_delete_cb, LV_EVENT_DELETE, ctx);
    lv_obj_set_width(mb, narrow ? 160 : 250);
    lv_msgbox_add_title(mb, "Esquecer BLE?");
    lv_msgbox_add_text(mb, "Remove apenas bonds do Trackpad.");
    lv_obj_t *btn_no = lv_msgbox_add_footer_button(mb, "Cancelar");
    lv_obj_set_style_bg_color(btn_no, lv_color_make(55, 58, 74), 0);
    lv_obj_t *btn_yes = lv_msgbox_add_footer_button(mb, "Esquecer");
    lv_obj_set_style_bg_color(btn_yes, lv_color_make(190, 30, 30), 0);
    lv_obj_add_event_cb(btn_no, on_forget_cancel_cb, LV_EVENT_CLICKED, ctx);
    lv_obj_add_event_cb(btn_yes, on_forget_confirm_cb, LV_EVENT_CLICKED, ctx);
    lv_obj_center(mb);
    ctx->confirm_msgbox = mb;
}

static lv_obj_t *create_row(lv_obj_t *list, int32_t row_h, bool narrow)
{
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_set_size(row, LV_PCT(100), row_h);
    lv_obj_set_style_bg_color(row, lv_color_make(35, 35, 48), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_make(60, 60, 80), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 6, 0);
    lv_obj_set_style_pad_hor(row, narrow ? 6 : 8, 0);
    lv_obj_set_style_pad_ver(row, narrow ? 4 : 2, 0);
    lv_obj_set_scrollable(row, false);
    return row;
}

static lv_obj_t *create_switch_row(lv_obj_t *list, bool narrow,
                                   const char *label_txt, bool checked,
                                   lv_event_cb_t cb, app_trackpad_ctx_t *ctx)
{
    lv_obj_t *row = create_row(list, 30, narrow);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl = lv_label_create(row);
    lv_label_set_text(lbl, label_txt);
    lv_obj_set_style_text_font(lbl, narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(240, 240, 240), 0);

    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, narrow ? 34 : 40, narrow ? 18 : 20);
    if (checked) {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, ctx);
    return sw;
}

static lv_obj_t *create_slider_row(lv_obj_t *list, bool narrow,
                                   const char *label_txt, int32_t min_v, int32_t max_v,
                                   int32_t cur_v, lv_obj_t **out_val_lbl,
                                   lv_event_cb_t cb, app_trackpad_ctx_t *ctx)
{
    lv_obj_t *row = create_row(list, narrow ? 44 : 36, narrow);
    if (narrow) {
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(row, 5, 0);

        lv_obj_t *top = lv_obj_create(row);
        lv_obj_set_size(top, LV_PCT(100), 14);
        lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(top, 0, 0);
        lv_obj_set_style_pad_all(top, 0, 0);
        lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(top, false);

        lv_obj_t *lbl = lv_label_create(top);
        lv_label_set_text(lbl, label_txt);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(lbl, lv_color_make(240, 240, 240), 0);

        lv_obj_t *val = lv_label_create(top);
        lv_obj_set_style_text_font(val, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(val, lv_color_make(180, 190, 220), 0);
        *out_val_lbl = val;

        lv_obj_t *sl = lv_slider_create(row);
        lv_obj_set_size(sl, LV_PCT(100), 8);
        lv_slider_set_range(sl, min_v, max_v);
        lv_slider_set_value(sl, cur_v, LV_ANIM_OFF);
        lv_obj_add_event_cb(sl, cb, LV_EVENT_VALUE_CHANGED, ctx);
        return sl;
    }

    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl = lv_label_create(row);
    lv_label_set_text(lbl, label_txt);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(240, 240, 240), 0);
    lv_obj_set_width(lbl, 94);

    lv_obj_t *sl = lv_slider_create(row);
    lv_obj_set_size(sl, 130, 8);
    lv_slider_set_range(sl, min_v, max_v);
    lv_slider_set_value(sl, cur_v, LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, cb, LV_EVENT_VALUE_CHANGED, ctx);

    lv_obj_t *val = lv_label_create(row);
    lv_obj_set_width(val, 36);
    lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(val, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(val, lv_color_make(180, 190, 220), 0);
    *out_val_lbl = val;
    return sl;
}

void trackpad_settings_create(app_trackpad_ctx_t *ctx, lv_obj_t *parent)
{
    if (ctx == NULL || parent == NULL) {
        return;
    }
    lv_display_t *disp = lv_display_get_default();
    int32_t pw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t ph = (disp != NULL) ? (lv_display_get_vertical_resolution(disp) - 30) : 142;
    if (pw <= 0) pw = 320;
    if (ph <= 0) ph = 142;

    bool narrow = (pw < 240);
    int32_t list_w = pw - 8;
    int32_t list_h = ph - 8;

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, list_w, list_h);
    lv_obj_align(list, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    ctx->settings_list = list;

    /* 1. Orientacao (Horizontal -> Vertical 0 -> Vertical 180) */
    lv_obj_t *btn_orient = ui_flex_list_add_button(list, NULL, narrow ? "Orient." : "Orientacao");
    lv_obj_add_event_cb(btn_orient, on_orient_click, LV_EVENT_CLICKED, ctx);
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_orient, 6, 0);
        lv_obj_set_style_text_font(btn_orient, &lv_font_montserrat_10, 0);
    }
    lv_obj_set_flex_align(btn_orient, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *lbl_o = lv_label_create(btn_orient);
    lv_obj_set_style_text_font(lbl_o, narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_o, lv_color_make(0, 180, 255), 0);
    ctx->lbl_orient_val = lbl_o;
    refresh_orient_label(ctx);

    /* 2. Fixar barras */
    ctx->sw_pin = create_switch_row(list, narrow,
                                    "Fixar barras", ctx->cfg.pin_bars,
                                    on_pin_changed, ctx);

    /* 3. Sensibilidade do cursor (0.5x..3.0x) */
    ctx->sl_sens = create_slider_row(list, narrow,
                                     narrow ? "Sensib." : "Sensibilidade",
                                     (int32_t)TRACKPAD_SENS_MIN_X10,
                                     (int32_t)TRACKPAD_SENS_MAX_X10,
                                     (int32_t)ctx->cfg.cursor_sens_x10,
                                     &ctx->lbl_sens_val,
                                     on_sens_changed, ctx);
    refresh_sens_label(ctx);

    /* 4. Scroll na borda direita (1 dedo) */
    ctx->sw_edge_scroll = create_switch_row(list, narrow,
                                            narrow ? "Scroll borda" : "Scroll na borda",
                                            ctx->cfg.edge_scroll,
                                            on_edge_scroll_changed, ctx);

    /* 5. Scroll natural */
    ctx->sw_nat_scroll = create_switch_row(list, narrow,
                                           "Scroll natural", ctx->cfg.natural_scroll,
                                           on_nat_scroll_changed, ctx);

    /* 5. Velocidade do scroll (1..5) */
    ctx->sl_scroll_spd = create_slider_row(list, narrow,
                                           "Vel. scroll",
                                           (int32_t)TRACKPAD_SCROLL_SPD_MIN,
                                           (int32_t)TRACKPAD_SCROLL_SPD_MAX,
                                           (int32_t)ctx->cfg.scroll_speed,
                                           &ctx->lbl_scroll_spd_val,
                                           on_scroll_spd_changed, ctx);
    refresh_scroll_spd_label(ctx);

    /* 6. Parear novo dispositivo */
    lv_obj_t *btn_pair = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH,
                                                 narrow ? "Parear novo" : "Parear novo dispositivo");
    lv_obj_add_event_cb(btn_pair, on_pair_new_click, LV_EVENT_CLICKED, ctx);
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_pair, 6, 0);
        lv_obj_set_style_text_font(btn_pair, &lv_font_montserrat_10, 0);
    }
    lv_obj_set_flex_align(btn_pair, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *lbl_ps = lv_label_create(btn_pair);
    lv_label_set_text(lbl_ps, "");
    lv_obj_set_style_text_font(lbl_ps, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(lbl_ps, lv_color_make(255, 200, 0), 0);
    ctx->lbl_pair_status = lbl_ps;

    /* 7. Esquecer dispositivos do Trackpad (com confirmacao) */
    lv_obj_t *btn_forget = ui_flex_list_add_button(list, LV_SYMBOL_TRASH,
                                                   narrow ? "Esquecer BLE" : "Esquecer disp. Trackpad");
    lv_obj_add_event_cb(btn_forget, on_forget_click, LV_EVENT_CLICKED, ctx);
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_forget, 6, 0);
        lv_obj_set_style_text_font(btn_forget, &lv_font_montserrat_10, 0);
    }
    lv_obj_set_style_border_color(btn_forget, lv_color_make(140, 50, 50), 0);
}

void trackpad_settings_destroy(app_trackpad_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    close_confirm_msgbox(ctx);
    ctx->settings_list = NULL;
    ctx->lbl_orient_val = NULL;
    ctx->sw_pin = NULL;
    ctx->sl_sens = NULL;
    ctx->lbl_sens_val = NULL;
    ctx->sw_edge_scroll = NULL;
    ctx->sw_nat_scroll = NULL;
    ctx->sl_scroll_spd = NULL;
    ctx->lbl_scroll_spd_val = NULL;
    ctx->lbl_pair_status = NULL;
}
