#ifndef YOUTUBE_SCREENS_H
#define YOUTUBE_SCREENS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"
#include "app_manager.h"
#include "youtube_proto.h"
#include "youtube_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define YT_MSG_QUEUE_CAP 24
#define YT_SEEN_HASH_CAP 16

typedef enum {
    YT_CONN_IDLE = 0,
    YT_CONN_WIFI_CONNECTING,
    YT_CONN_WIFI_FAILED,
    YT_CONN_CONNECTING,
    YT_CONN_OFFLINE,
    YT_CONN_CONNECTED,
    YT_CONN_RECONNECTING
} yt_conn_state_t;

typedef struct {
    const app_runtime_api_t *api;
    bool wifi_acquired;

    /* Dados compartilhados com a task HTTP InnerTube */
    yt_channel_list_t channels;
    yt_chan_status_t status[YT_MAX_CHANNELS];
    char active_channel[YT_MAX_CHANNEL_LEN];
    yt_conn_state_t conn_state;
    bool status_dirty;
    bool channels_dirty;
    bool clear_feed_pending;

    /* Ring buffer de mensagens recebidas */
    yt_chat_msg_t queue[YT_MSG_QUEUE_CAP];
    uint8_t q_head;
    uint8_t q_tail;
    uint8_t q_count;

    /* Deduplicacao leve de mensagens entre polls */
    uint32_t seen_hashes[YT_SEEN_HASH_CAP];
    uint8_t seen_pos;
    uint8_t seen_count;

    /* Buffers e parsers em streaming alocados junto com o contexto (zero static/stack grande) */
    yt_chat_parser_t parser;
    char rx_buf[1024];
    char req_buf[1408];
    char cont_buf[YT_MAX_CONT_LEN];
    char client_ver[YT_MAX_VER_LEN];

    /* Historico das ultimas mensagens exibidas (preservado ao rotacionar a tela) */
    yt_chat_msg_t history[YT_MAX_FEED_MSGS];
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
    yt_conn_state_t rendered_conn_state;
    char rendered_channel[YT_MAX_CHANNEL_LEN];

    /* Configuracoes do app */
    yt_font_size_t font_size;
    lv_obj_t *settings_list;
    lv_obj_t *lbl_font_val;
    lv_timer_t *timer;
} app_youtube_ctx_t;

/* Client (FreeRTOS + esp_http_client no ESP32, mock no PC Simulator) */
void youtube_client_start(app_youtube_ctx_t *ctx);
void youtube_client_stop(app_youtube_ctx_t *ctx);
void youtube_client_select_channel(app_youtube_ctx_t *ctx, const char *channel);
void youtube_client_request_status_refresh(app_youtube_ctx_t *ctx);
void youtube_client_notify_channels_changed(app_youtube_ctx_t *ctx);
bool youtube_client_pop_msg(app_youtube_ctx_t *ctx, yt_chat_msg_t *out);
void youtube_client_push_msg(app_youtube_ctx_t *ctx, const yt_chat_msg_t *msg);
void youtube_client_reset_dedup(app_youtube_ctx_t *ctx);
void youtube_client_lock(void);
void youtube_client_unlock(void);
void youtube_client_tick_mock(app_youtube_ctx_t *ctx, uint32_t now_ms);

/* Telas */
void youtube_list_screen_create(app_youtube_ctx_t *ctx, lv_obj_t *parent);
void youtube_list_screen_destroy(app_youtube_ctx_t *ctx);
void youtube_chat_screen_create(app_youtube_ctx_t *ctx, lv_obj_t *parent);
void youtube_chat_screen_destroy(app_youtube_ctx_t *ctx);
void youtube_settings_create(app_youtube_ctx_t *ctx, lv_obj_t *parent);
void youtube_settings_destroy(app_youtube_ctx_t *ctx);
void youtube_screens_ensure_timer(app_youtube_ctx_t *ctx);
void youtube_screens_stop_timer(app_youtube_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* YOUTUBE_SCREENS_H */
