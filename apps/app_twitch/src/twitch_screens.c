#include "twitch_screens.h"
#include "ui_fonts.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>

#define TWITCH_COL_BG       lv_color_make(14, 14, 16)    /* #0E0E10 */
#define TWITCH_COL_HEADER   lv_color_make(24, 24, 27)    /* #18181B */
#define TWITCH_COL_CARD     lv_color_make(31, 31, 36)    /* #1F1F24 */
#define TWITCH_COL_BORDER   lv_color_make(50, 50, 60)    /* #32323C */
#define TWITCH_COL_ACCENT   lv_color_make(145, 70, 255)  /* #9146FF */
#define TWITCH_COL_TEXT     lv_color_make(239, 239, 241) /* #EFEFF1 */
#define TWITCH_COL_MUTED    lv_color_make(165, 165, 178)
#define TWITCH_COL_ONLINE   lv_color_make(0, 230, 118)
#define TWITCH_COL_WARN     lv_color_make(255, 185, 0)
#define TWITCH_COL_ERR      lv_color_make(235, 65, 65)

static int32_t disp_w(void)
{
    lv_display_t *d = lv_display_get_default();
    int32_t w = (d != NULL) ? lv_display_get_horizontal_resolution(d) : 320;
    return (w > 0) ? w : 320;
}

static const char *status_text(twitch_chan_status_t st)
{
    if (st == TWITCH_CHAN_ONLINE) return "ONLINE";
    if (st == TWITCH_CHAN_OFFLINE) return "OFFLINE";
    return "?";
}

static lv_color_t status_color(twitch_chan_status_t st)
{
    if (st == TWITCH_CHAN_ONLINE) return TWITCH_COL_ONLINE;
    if (st == TWITCH_CHAN_OFFLINE) return lv_color_make(110, 110, 122);
    return TWITCH_COL_WARN;
}

static const char *conn_label(twitch_conn_state_t st)
{
    switch (st) {
        case TWITCH_CONN_WIFI_CONNECTING: return "Wi-Fi...";
        case TWITCH_CONN_WIFI_FAILED:     return "Sem Wi-Fi";
        case TWITCH_CONN_IRC_CONNECTING:  return "Conectando";
        case TWITCH_CONN_IRC_CONNECTED:   return "Ao vivo";
        case TWITCH_CONN_IRC_RECONNECTING:return "Reconect.";
        default:                          return "Pronto";
    }
}

static lv_color_t conn_color(twitch_conn_state_t st)
{
    switch (st) {
        case TWITCH_CONN_IRC_CONNECTED:   return TWITCH_COL_ONLINE;
        case TWITCH_CONN_WIFI_FAILED:     return TWITCH_COL_ERR;
        case TWITCH_CONN_WIFI_CONNECTING:
        case TWITCH_CONN_IRC_CONNECTING:
        case TWITCH_CONN_IRC_RECONNECTING:return TWITCH_COL_WARN;
        default:                          return lv_color_make(120, 120, 134);
    }
}

static void rebuild_channel_cards(app_twitch_ctx_t *ctx);

static void on_enter_chan_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) return;
    lv_obj_t *btn = (lv_obj_t *)lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(btn);

    char name[TWITCH_MAX_CHANNEL_LEN] = {0};
    twitch_client_lock();
    if (idx >= 0 && idx < (int)ctx->channels.count) {
        snprintf(name, sizeof(name), "%s", ctx->channels.names[idx]);
    }
    twitch_client_unlock();
    if (name[0] == '\0') return;

    twitch_client_select_channel(ctx, name);
    if (ctx->api != NULL && ctx->api->goto_page != NULL) {
        ctx->api->goto_page(1);
    }
}

static char s_pending_del_chan[TWITCH_MAX_CHANNEL_LEN] = {0};

static void on_remove_chan_confirmed(bool confirmed, void *user_data)
{
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)user_data;
    if (!confirmed || ctx == NULL || s_pending_del_chan[0] == '\0') {
        s_pending_del_chan[0] = '\0';
        return;
    }
    char target[TWITCH_MAX_CHANNEL_LEN];
    snprintf(target, sizeof(target), "%s", s_pending_del_chan);
    s_pending_del_chan[0] = '\0';

    twitch_client_lock();
    int idx = -1;
    for (int i = 0; i < (int)ctx->channels.count; i++) {
        if (strcmp(ctx->channels.names[i], target) == 0) {
            idx = i;
            break;
        }
    }
    if (idx >= 0 && twitch_storage_remove_channel(&ctx->channels, target)) {
        (void)twitch_storage_save(&ctx->channels);
        for (int j = idx; j < TWITCH_MAX_CHANNELS - 1; j++) {
            ctx->status[j] = ctx->status[j + 1];
        }
        ctx->status[TWITCH_MAX_CHANNELS - 1] = TWITCH_CHAN_UNKNOWN;
        ctx->channels_dirty = true;
    }
    twitch_client_unlock();
    rebuild_channel_cards(ctx);
}

static void on_remove_chan_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) return;
    lv_obj_t *btn = (lv_obj_t *)lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(btn);

    s_pending_del_chan[0] = '\0';
    twitch_client_lock();
    if (idx >= 0 && idx < (int)ctx->channels.count) {
        snprintf(s_pending_del_chan, sizeof(s_pending_del_chan), "%s", ctx->channels.names[idx]);
    }
    twitch_client_unlock();
    if (s_pending_del_chan[0] == '\0') {
        return;
    }
    static char s_msg[64];
    snprintf(s_msg, sizeof(s_msg), "Remover '#%s' da lista?", s_pending_del_chan);
    ui_confirm_opts_t opts = {
        .title = "Remover canal?",
        .message = s_msg,
        .confirm_label = "Remover",
        .cancel_label = "Cancelar",
        .destructive = true,
    };
    (void)shell_ui_show_confirm(&opts, on_remove_chan_confirmed, ctx);
}

static void on_add_chan_kbd_done(bool confirmed, const char *text, void *user_data)
{
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)user_data;
    if (!confirmed || ctx == NULL || text == NULL || text[0] == '\0') {
        return;
    }
    bool added = false;
    twitch_client_lock();
    if (twitch_storage_add_channel(&ctx->channels, text)) {
        (void)twitch_storage_save(&ctx->channels);
        ctx->status[ctx->channels.count - 1] = TWITCH_CHAN_UNKNOWN;
        ctx->channels_dirty = true;
        added = true;
    }
    twitch_client_unlock();
    if (added) {
        twitch_client_request_status_refresh(ctx);
        rebuild_channel_cards(ctx);
    }
}

static void on_add_chan_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) return;
    ui_keyboard_opts_t opts = {
        .title = "Adicionar Canal",
        .initial_text = "",
        .placeholder = "ex: gaules",
        .mode = UI_KBD_MODE_TEXT,
        .max_len = 25,
        .allow_empty = false,
    };
    (void)shell_ui_show_keyboard(&opts, on_add_chan_kbd_done, ctx);
}

static void on_refresh_status_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx != NULL) {
        twitch_client_request_status_refresh(ctx);
    }
}

static void rebuild_channel_cards(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL || ctx->chan_list == NULL) {
        return;
    }
    lv_obj_clean(ctx->chan_list);

    bool narrow = (disp_w() < 240);
    twitch_channel_list_t snap;
    twitch_chan_status_t st_snap[TWITCH_MAX_CHANNELS];

    twitch_client_lock();
    snap = ctx->channels;
    memcpy(st_snap, ctx->status, sizeof(st_snap));
    ctx->channels_dirty = false;
    ctx->status_dirty = false;
    twitch_client_unlock();

    for (uint8_t i = 0; i < snap.count; i++) {
        lv_obj_t *card = lv_obj_create(ctx->chan_list);
        lv_obj_set_size(card, lv_pct(100), narrow ? 46 : 40);
        lv_obj_set_style_bg_color(card, TWITCH_COL_CARD, 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(card, TWITCH_COL_BORDER, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_radius(card, 8, 0);
        lv_obj_set_style_pad_hor(card, narrow ? 6 : 8, 0);
        lv_obj_set_style_pad_ver(card, 4, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(card, false);

        lv_obj_t *left = lv_obj_create(card);
        lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(left, 1);
        lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(left, 0, 0);
        lv_obj_set_style_pad_all(left, 0, 0);
        lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(left, 1, 0);
        lv_obj_set_scrollable(left, false);

        lv_obj_t *lbl_name = lv_label_create(left);
        lv_label_set_text_fmt(lbl_name, "#%s", snap.names[i]);
        lv_obj_set_style_text_font(lbl_name, narrow ? &ui_font_10 : &ui_font_12, 0);
        lv_obj_set_style_text_color(lbl_name, TWITCH_COL_TEXT, 0);
        lv_label_set_long_mode(lbl_name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(lbl_name, lv_pct(100));

        lv_obj_t *st_row = lv_obj_create(left);
        lv_obj_set_size(st_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(st_row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(st_row, 0, 0);
        lv_obj_set_style_pad_all(st_row, 0, 0);
        lv_obj_set_flex_flow(st_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(st_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(st_row, 4, 0);
        lv_obj_set_scrollable(st_row, false);

        lv_obj_t *dot = lv_obj_create(st_row);
        lv_obj_set_size(dot, 6, 6);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, status_color(st_snap[i]), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(dot, 0, 0);

        lv_obj_t *lbl_st = lv_label_create(st_row);
        lv_label_set_text(lbl_st, status_text(st_snap[i]));
        lv_obj_set_style_text_font(lbl_st, &ui_font_10, 0);
        lv_obj_set_style_text_color(lbl_st, status_color(st_snap[i]), 0);

        lv_obj_t *right = lv_obj_create(card);
        lv_obj_set_size(right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(right, 0, 0);
        lv_obj_set_style_pad_all(right, 0, 0);
        lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(right, 4, 0);
        lv_obj_set_scrollable(right, false);

        lv_obj_t *btn_enter = lv_button_create(right);
        lv_obj_set_size(btn_enter, narrow ? 42 : 60, 26);
        lv_obj_set_style_bg_color(btn_enter, TWITCH_COL_ACCENT, 0);
        lv_obj_set_style_border_width(btn_enter, 0, 0);
        lv_obj_set_style_radius(btn_enter, 6, 0);
        lv_obj_set_style_shadow_width(btn_enter, 0, 0);
        lv_obj_set_user_data(btn_enter, (void *)(intptr_t)i);
        lv_obj_add_event_cb(btn_enter, on_enter_chan_click, LV_EVENT_CLICKED, ctx);

        lv_obj_t *lbl_ent = lv_label_create(btn_enter);
        lv_label_set_text(lbl_ent, narrow ? "IR" : "ENTRAR");
        lv_obj_set_style_text_font(lbl_ent, &ui_font_10, 0);
        lv_obj_set_style_text_color(lbl_ent, lv_color_make(255, 255, 255), 0);
        lv_obj_center(lbl_ent);

        lv_obj_t *btn_del = lv_button_create(right);
        lv_obj_set_size(btn_del, 24, 26);
        lv_obj_set_style_bg_color(btn_del, lv_color_make(46, 32, 36), 0);
        lv_obj_set_style_border_color(btn_del, lv_color_make(120, 48, 56), 0);
        lv_obj_set_style_border_width(btn_del, 1, 0);
        lv_obj_set_style_radius(btn_del, 6, 0);
        lv_obj_set_style_shadow_width(btn_del, 0, 0);
        lv_obj_set_user_data(btn_del, (void *)(intptr_t)i);
        lv_obj_add_event_cb(btn_del, on_remove_chan_click, LV_EVENT_CLICKED, ctx);

        lv_obj_t *lbl_del = lv_label_create(btn_del);
        lv_label_set_text(lbl_del, LV_SYMBOL_TRASH);
        lv_obj_set_style_text_font(lbl_del, &ui_font_10, 0);
        lv_obj_set_style_text_color(lbl_del, lv_color_make(235, 130, 135), 0);
        lv_obj_center(lbl_del);
    }

    if (snap.count < TWITCH_MAX_CHANNELS) {
        lv_obj_t *btn_add = ui_flex_list_add_button(ctx->chan_list, LV_SYMBOL_PLUS, "Adicionar Canal");
        lv_obj_set_style_bg_color(btn_add, lv_color_make(28, 22, 42), 0);
        lv_obj_set_style_border_color(btn_add, TWITCH_COL_ACCENT, 0);
        lv_obj_set_style_border_width(btn_add, 1, 0);
        if (narrow) {
            lv_obj_set_style_text_font(btn_add, &ui_font_10, 0);
        }
        lv_obj_add_event_cb(btn_add, on_add_chan_click, LV_EVENT_CLICKED, ctx);
    }
}

static const lv_font_t *font_for_chat_size(twitch_font_size_t sz)
{
    if (sz == TWITCH_FONT_SMALL) return &ui_font_10;
    if (sz == TWITCH_FONT_LARGE) return &ui_font_14;
    return &ui_font_12;
}

static const char *label_for_chat_size(twitch_font_size_t sz, bool narrow)
{
    if (sz == TWITCH_FONT_SMALL) return narrow ? "Peq. 10" : "Pequena (10)";
    if (sz == TWITCH_FONT_LARGE) return narrow ? "Grd. 14" : "Grande (14)";
    return narrow ? "Méd. 12" : "Média (12)";
}

static void apply_feed_font_size(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL || ctx->chat_feed == NULL) {
        return;
    }
    const lv_font_t *font = font_for_chat_size(ctx->font_size);
    uint32_t cnt = lv_obj_get_child_count(ctx->chat_feed);
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *child = lv_obj_get_child(ctx->chat_feed, (int32_t)i);
        if (child != NULL) {
            lv_obj_set_style_text_font(child, font, 0);
        }
    }
    lv_obj_scroll_to_y(ctx->chat_feed, LV_COORD_MAX, LV_ANIM_OFF);
}

static void history_clear(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    ctx->hist_head = 0;
    ctx->hist_count = 0;
}

static void history_push(app_twitch_ctx_t *ctx, const twitch_chat_msg_t *msg)
{
    if (ctx == NULL || msg == NULL) {
        return;
    }
    if (ctx->hist_count < TWITCH_MAX_FEED_MSGS) {
        uint8_t idx = (uint8_t)((ctx->hist_head + ctx->hist_count) % TWITCH_MAX_FEED_MSGS);
        ctx->history[idx] = *msg;
        ctx->hist_count++;
    } else {
        ctx->history[ctx->hist_head] = *msg;
        ctx->hist_head = (uint8_t)((ctx->hist_head + 1U) % TWITCH_MAX_FEED_MSGS);
    }
}

static void append_chat_label(app_twitch_ctx_t *ctx, const twitch_chat_msg_t *msg)
{
    if (ctx == NULL || ctx->chat_feed == NULL || msg == NULL) {
        return;
    }

    while (lv_obj_get_child_count(ctx->chat_feed) >= TWITCH_MAX_FEED_MSGS) {
        lv_obj_t *oldest = lv_obj_get_child(ctx->chat_feed, 0);
        if (oldest == NULL) {
            break;
        }
        lv_obj_delete(oldest);
    }

    char formatted[TWITCH_MAX_USER_LEN + TWITCH_MAX_MSG_LEN + 20];
    if (twitch_format_recolor_line(msg, formatted, sizeof(formatted)) <= 0) {
        return;
    }

    lv_obj_t *lbl = lv_label_create(ctx->chat_feed);
    lv_obj_set_width(lbl, lv_pct(100));
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_recolor(lbl, true);
    lv_obj_set_style_text_font(lbl, font_for_chat_size(ctx->font_size), 0);
    lv_obj_set_style_text_color(lbl, TWITCH_COL_TEXT, 0);
    lv_label_set_text(lbl, formatted);

    ctx->feed_count = (int32_t)lv_obj_get_child_count(ctx->chat_feed);
    lv_obj_scroll_to_y(ctx->chat_feed, LV_COORD_MAX, LV_ANIM_OFF);
}

static void append_chat_message(app_twitch_ctx_t *ctx, const twitch_chat_msg_t *msg)
{
    if (ctx == NULL || msg == NULL) {
        return;
    }
    history_push(ctx, msg);
    if (ctx->chat_feed != NULL) {
        append_chat_label(ctx, msg);
    }
}

static void update_chat_header(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL || ctx->chat_header_lbl == NULL || ctx->chat_status_lbl == NULL) {
        return;
    }
    twitch_conn_state_t st;
    char chan[TWITCH_MAX_CHANNEL_LEN];
    twitch_client_lock();
    st = ctx->conn_state;
    snprintf(chan, sizeof(chan), "%s", ctx->active_channel);
    twitch_client_unlock();

    if (st != ctx->rendered_conn_state || strcmp(chan, ctx->rendered_channel) != 0) {
        ctx->rendered_conn_state = st;
        snprintf(ctx->rendered_channel, sizeof(ctx->rendered_channel), "%s", chan);
        if (chan[0] != '\0') {
            lv_label_set_text_fmt(ctx->chat_header_lbl, "#%s", chan);
        } else {
            lv_label_set_text(ctx->chat_header_lbl, "Escolha um canal");
        }
        lv_label_set_text(ctx->chat_status_lbl, conn_label(st));
        lv_obj_set_style_text_color(ctx->chat_status_lbl, conn_color(st), 0);
        if (ctx->chat_dot != NULL) {
            lv_obj_set_style_bg_color(ctx->chat_dot, conn_color(st), 0);
        }
    }
}

static void twitch_timer_cb(lv_timer_t *t)
{
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_timer_get_user_data(t);
    if (ctx == NULL) {
        return;
    }

    twitch_client_tick_mock(ctx, lv_tick_get());

    bool need_list_rebuild = false;
    bool need_clear_feed = false;
    twitch_client_lock();
    if (ctx->channels_dirty || ctx->status_dirty) {
        need_list_rebuild = true;
    }
    if (ctx->clear_feed_pending) {
        ctx->clear_feed_pending = false;
        need_clear_feed = true;
    }
    twitch_client_unlock();

    if (need_list_rebuild && ctx->chan_list != NULL) {
        rebuild_channel_cards(ctx);
    }

    if (need_clear_feed) {
        history_clear(ctx);
        if (ctx->chat_feed != NULL) {
            lv_obj_clean(ctx->chat_feed);
            ctx->feed_count = 0;
        }
    }

    update_chat_header(ctx);

    twitch_chat_msg_t msg;
    while (twitch_client_pop_msg(ctx, &msg)) {
        append_chat_message(ctx, &msg);
    }
}

void twitch_screens_ensure_timer(app_twitch_ctx_t *ctx)
{
    if (ctx != NULL && ctx->timer == NULL) {
        ctx->timer = lv_timer_create(twitch_timer_cb, 100, ctx);
    }
}

void twitch_screens_stop_timer(app_twitch_ctx_t *ctx)
{
    if (ctx != NULL && ctx->timer != NULL) {
        lv_timer_del(ctx->timer);
        ctx->timer = NULL;
    }
}

void twitch_list_screen_create(app_twitch_ctx_t *ctx, lv_obj_t *parent)
{
    if (ctx == NULL || parent == NULL) {
        return;
    }
    int32_t dw = disp_w();
    bool narrow = (dw < 240);

    ctx->list_root = parent;
    lv_obj_set_style_bg_color(parent, TWITCH_COL_BG, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(parent, 0, 0);

    lv_obj_t *hdr = lv_obj_create(parent);
    lv_obj_set_size(hdr, lv_pct(100), 26);
    lv_obj_set_style_bg_color(hdr, TWITCH_COL_HEADER, 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(hdr, TWITCH_COL_BORDER, 0);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 10, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(hdr, false);

    lv_obj_t *title = lv_label_create(hdr);
    lv_label_set_text(title, narrow ? "Canais" : "Canais Twitch");
    lv_obj_set_style_text_font(title, narrow ? &ui_font_12 : &ui_font_14, 0);
    lv_obj_set_style_text_color(title, TWITCH_COL_ACCENT, 0);

    lv_obj_t *btn_ref = lv_button_create(hdr);
    lv_obj_set_size(btn_ref, 24, 20);
    lv_obj_set_style_bg_color(btn_ref, lv_color_make(40, 40, 50), 0);
    lv_obj_set_style_border_width(btn_ref, 0, 0);
    lv_obj_set_style_radius(btn_ref, 5, 0);
    lv_obj_set_style_shadow_width(btn_ref, 0, 0);
    lv_obj_add_event_cb(btn_ref, on_refresh_status_click, LV_EVENT_CLICKED, ctx);

    lv_obj_t *lbl_ref = lv_label_create(btn_ref);
    lv_label_set_text(lbl_ref, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(lbl_ref, &ui_font_10, 0);
    lv_obj_set_style_text_color(lbl_ref, TWITCH_COL_TEXT, 0);
    lv_obj_center(lbl_ref);

    ctx->chan_list = ui_flex_list_create(parent);
    lv_obj_set_width(ctx->chan_list, lv_pct(100));
    lv_obj_set_flex_grow(ctx->chan_list, 1);
    lv_obj_set_style_bg_color(ctx->chan_list, TWITCH_COL_BG, 0);
    lv_obj_set_style_border_width(ctx->chan_list, 0, 0);
    lv_obj_set_style_radius(ctx->chan_list, 0, 0);
    lv_obj_set_style_pad_hor(ctx->chan_list, 8, 0);
    lv_obj_set_style_pad_ver(ctx->chan_list, 6, 0);
    lv_obj_set_style_pad_row(ctx->chan_list, 5, 0);

    rebuild_channel_cards(ctx);
    twitch_screens_ensure_timer(ctx);
}

void twitch_list_screen_destroy(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) return;
    ctx->list_root = NULL;
    ctx->chan_list = NULL;
}

void twitch_chat_screen_create(app_twitch_ctx_t *ctx, lv_obj_t *parent)
{
    if (ctx == NULL || parent == NULL) {
        return;
    }
    int32_t dw = disp_w();
    bool narrow = (dw < 240);

    ctx->chat_root = parent;
    lv_obj_set_style_bg_color(parent, TWITCH_COL_BG, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(parent, 0, 0);

    lv_obj_t *hdr = lv_obj_create(parent);
    lv_obj_set_size(hdr, lv_pct(100), 26);
    lv_obj_set_style_bg_color(hdr, TWITCH_COL_HEADER, 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(hdr, TWITCH_COL_BORDER, 0);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 10, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(hdr, false);

    lv_obj_t *left = lv_obj_create(hdr);
    lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(left, 6, 0);
    lv_obj_set_scrollable(left, false);

    ctx->chat_dot = lv_obj_create(left);
    lv_obj_set_size(ctx->chat_dot, 8, 8);
    lv_obj_set_style_radius(ctx->chat_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ctx->chat_dot, TWITCH_COL_MUTED, 0);
    lv_obj_set_style_bg_opa(ctx->chat_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->chat_dot, 0, 0);

    ctx->chat_header_lbl = lv_label_create(left);
    lv_label_set_text(ctx->chat_header_lbl, "Escolha um canal");
    lv_obj_set_style_text_font(ctx->chat_header_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(ctx->chat_header_lbl, TWITCH_COL_TEXT, 0);
    lv_label_set_long_mode(ctx->chat_header_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(ctx->chat_header_lbl, 1);

    ctx->chat_status_lbl = lv_label_create(hdr);
    lv_label_set_text(ctx->chat_status_lbl, "Pronto");
    lv_obj_set_style_text_font(ctx->chat_status_lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(ctx->chat_status_lbl, TWITCH_COL_MUTED, 0);

    ctx->chat_feed = lv_obj_create(parent);
    lv_obj_set_width(ctx->chat_feed, lv_pct(100));
    lv_obj_set_flex_grow(ctx->chat_feed, 1);
    lv_obj_set_style_bg_color(ctx->chat_feed, TWITCH_COL_BG, 0);
    lv_obj_set_style_bg_opa(ctx->chat_feed, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->chat_feed, 0, 0);
    lv_obj_set_style_radius(ctx->chat_feed, 0, 0);
    lv_obj_set_style_pad_hor(ctx->chat_feed, 10, 0);
    lv_obj_set_style_pad_ver(ctx->chat_feed, 6, 0);
    lv_obj_set_style_pad_row(ctx->chat_feed, 3, 0);
    lv_obj_set_flex_flow(ctx->chat_feed, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(ctx->chat_feed, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_scroll_dir(ctx->chat_feed, LV_DIR_VER);

    ctx->feed_count = 0;
    for (uint8_t i = 0; i < ctx->hist_count; i++) {
        uint8_t idx = (uint8_t)((ctx->hist_head + i) % TWITCH_MAX_FEED_MSGS);
        append_chat_label(ctx, &ctx->history[idx]);
    }
    if (ctx->hist_count > 0) {
        lv_obj_scroll_to_y(ctx->chat_feed, LV_COORD_MAX, LV_ANIM_OFF);
    }
    ctx->rendered_conn_state = (twitch_conn_state_t)(-1);
    ctx->rendered_channel[0] = '\0';
    update_chat_header(ctx);
    twitch_screens_ensure_timer(ctx);
}

void twitch_chat_screen_destroy(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) return;
    ctx->chat_root = NULL;
    ctx->chat_dot = NULL;
    ctx->chat_header_lbl = NULL;
    ctx->chat_status_lbl = NULL;
    ctx->chat_feed = NULL;
    ctx->feed_count = 0;
}

static void on_settings_refresh(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx != NULL) {
        twitch_client_request_status_refresh(ctx);
    }
}

static void on_settings_reset_defaults(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) return;
    twitch_client_lock();
    twitch_storage_reset_defaults(&ctx->channels);
    (void)twitch_storage_save(&ctx->channels);
    memset(ctx->status, 0, sizeof(ctx->status));
    ctx->channels_dirty = true;
    twitch_client_unlock();
    twitch_client_request_status_refresh(ctx);
}

#ifdef PC_SIMULATOR
static void on_settings_pc_real_irc(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    if (ctx != NULL) {
        twitch_client_set_pc_real_irc(ctx, lv_obj_has_state(sw, LV_STATE_CHECKED));
    }
}
#endif

static void on_settings_font_size(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)lv_event_get_user_data(e);
    if (ctx == NULL) return;
    ctx->font_size = (twitch_font_size_t)(((int)ctx->font_size + 1) % 3);
    (void)twitch_storage_save_font_size(ctx->font_size);
    apply_feed_font_size(ctx);
    if (ctx->lbl_font_val != NULL) {
        lv_label_set_text(ctx->lbl_font_val, label_for_chat_size(ctx->font_size, disp_w() < 240));
    }
}

void twitch_settings_create(app_twitch_ctx_t *ctx, lv_obj_t *parent)
{
    if (ctx == NULL || parent == NULL) {
        return;
    }
    int32_t dw = disp_w();
    bool narrow = (dw < 240);

    int32_t body_h = shell_ui_get_subscreen_body_height();
    ctx->settings_list = ui_flex_list_create(parent);
    lv_obj_set_size(ctx->settings_list, narrow ? (dw - 8) : 304, body_h - 12);
    lv_obj_align(ctx->settings_list, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_bg_color(ctx->settings_list, TWITCH_COL_HEADER, 0);
    lv_obj_set_style_border_color(ctx->settings_list, TWITCH_COL_BORDER, 0);
    lv_obj_set_style_border_width(ctx->settings_list, 1, 0);
    lv_obj_set_style_radius(ctx->settings_list, 6, 0);
    lv_obj_set_style_pad_all(ctx->settings_list, 4, 0);

    lv_obj_t *btn_font = ui_flex_list_add_button(ctx->settings_list, LV_SYMBOL_EDIT,
                                                 narrow ? "Fonte chat" : "Tamanho da fonte");
    if (narrow) lv_obj_set_style_text_font(btn_font, &ui_font_10, 0);
    lv_obj_set_flex_align(btn_font, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ctx->lbl_font_val = lv_label_create(btn_font);
    lv_label_set_text(ctx->lbl_font_val, label_for_chat_size(ctx->font_size, narrow));
    lv_obj_set_style_text_font(ctx->lbl_font_val, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_font_val, lv_color_make(0, 180, 255), 0);
    lv_obj_add_event_cb(btn_font, on_settings_font_size, LV_EVENT_CLICKED, ctx);

    lv_obj_t *btn_ref = ui_flex_list_add_button(ctx->settings_list, LV_SYMBOL_REFRESH, "Atualizar status");
    if (narrow) lv_obj_set_style_text_font(btn_ref, &ui_font_10, 0);
    lv_obj_add_event_cb(btn_ref, on_settings_refresh, LV_EVENT_CLICKED, ctx);

    lv_obj_t *btn_def = ui_flex_list_add_button(ctx->settings_list, LV_SYMBOL_LIST, "Restaurar padrão");
    if (narrow) lv_obj_set_style_text_font(btn_def, &ui_font_10, 0);
    lv_obj_add_event_cb(btn_def, on_settings_reset_defaults, LV_EVENT_CLICKED, ctx);

#ifdef PC_SIMULATOR
    (void)ui_flex_list_add_switch(ctx->settings_list,
                                  narrow ? "IRC Winsock" : "IRC Real (Winsock)",
                                  ctx->pc_real_irc,
                                  on_settings_pc_real_irc,
                                  ctx);
#endif
}

void twitch_settings_destroy(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) return;
    ctx->settings_list = NULL;
    ctx->lbl_font_val = NULL;
}
