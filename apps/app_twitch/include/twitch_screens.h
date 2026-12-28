#ifndef TWITCH_SCREENS_H
#define TWITCH_SCREENS_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "app_manager.h"
#include "twitch_irc.h"
#include "twitch_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TWITCH_MSG_QUEUE_CAP 16

typedef enum {
    TWITCH_CONN_IDLE = 0,
    TWITCH_CONN_WIFI_CONNECTING,
    TWITCH_CONN_WIFI_FAILED,
    TWITCH_CONN_IRC_CONNECTING,
    TWITCH_CONN_IRC_CONNECTED,
    TWITCH_CONN_IRC_RECONNECTING
} twitch_conn_state_t;

typedef struct {
    const app_runtime_api_t *api;
    bool wifi_acquired;

    /* Dados compartilhados com a task/thread IRC */
    twitch_channel_list_t channels;
    twitch_chan_status_t status[TWITCH_MAX_CHANNELS];
    char active_channel[TWITCH_MAX_CHANNEL_LEN];
    twitch_conn_state_t conn_state;
    bool status_dirty;
    bool channels_dirty;
    bool clear_feed_pending;
    bool pc_real_irc;

    /* Ring buffer de mensagens recebidas */
    twitch_chat_msg_t queue[TWITCH_MSG_QUEUE_CAP];
    uint8_t q_head;
    uint8_t q_tail;
    uint8_t q_count;

    /* Historico das ultimas mensagens exibidas (preservado ao rotacionar a tela) */
    twitch_chat_msg_t history[TWITCH_MAX_FEED_MSGS];
    uint8_t hist_head;
    uint8_t hist_count;

    /* UI pagina 0: Lista de Canais */
    lv_obj_t *list_root;
    lv_obj_t *chan_list;

    /* UI pagina 1: Chat Ao Vivo */
    lv_obj_t *chat_root;
    lv_obj_t *chat_dot;
    lv_obj_t *chat_header_lbl;
    lv_obj_t *chat_status_lbl;
    lv_obj_t *chat_feed;
    int32_t feed_count;
    twitch_conn_state_t rendered_conn_state;
    char rendered_channel[TWITCH_MAX_CHANNEL_LEN];

    /* Configuracoes do app */
    twitch_font_size_t font_size;
    lv_obj_t *settings_list;
    lv_obj_t *lbl_font_val;
    lv_timer_t *timer;
} app_twitch_ctx_t;

/* Client (FreeRTOS/lwIP no ESP32, mock + Winsock opcional no PC) */
void twitch_client_start(app_twitch_ctx_t *ctx);
void twitch_client_stop(app_twitch_ctx_t *ctx);
void twitch_client_select_channel(app_twitch_ctx_t *ctx, const char *channel);
void twitch_client_request_status_refresh(app_twitch_ctx_t *ctx);
void twitch_client_notify_channels_changed(app_twitch_ctx_t *ctx);
void twitch_client_set_pc_real_irc(app_twitch_ctx_t *ctx, bool real_irc);
bool twitch_client_pop_msg(app_twitch_ctx_t *ctx, twitch_chat_msg_t *out);
void twitch_client_push_msg(app_twitch_ctx_t *ctx, const twitch_chat_msg_t *msg);
void twitch_client_lock(void);
void twitch_client_unlock(void);
void twitch_client_tick_mock(app_twitch_ctx_t *ctx, uint32_t now_ms);

/* Telas */
void twitch_list_screen_create(app_twitch_ctx_t *ctx, lv_obj_t *parent);
void twitch_list_screen_destroy(app_twitch_ctx_t *ctx);
void twitch_chat_screen_create(app_twitch_ctx_t *ctx, lv_obj_t *parent);
void twitch_chat_screen_destroy(app_twitch_ctx_t *ctx);
void twitch_settings_create(app_twitch_ctx_t *ctx, lv_obj_t *parent);
void twitch_settings_destroy(app_twitch_ctx_t *ctx);
void twitch_screens_ensure_timer(app_twitch_ctx_t *ctx);
void twitch_screens_stop_timer(app_twitch_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* TWITCH_SCREENS_H */
