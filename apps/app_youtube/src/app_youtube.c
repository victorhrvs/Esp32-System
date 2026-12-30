#include "app_youtube.h"
#include "youtube_screens.h"
#include "wifi_service.h"
#include "shell_ui.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "app_youtube";

static app_youtube_ctx_t *s_ctx = NULL;

static void on_inject_chat_msg(const yt_chat_msg_t *msg, void *user_data)
{
    youtube_client_push_msg((app_youtube_ctx_t *)user_data, msg);
}

static bool youtube_on_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = (app_youtube_ctx_t *)calloc(1, sizeof(app_youtube_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Failed to allocate app_youtube context");
        return false;
    }

    s_ctx->api = api;
    (void)youtube_storage_load(&s_ctx->channels);
    s_ctx->font_size = youtube_storage_load_font_size();
    youtube_chat_parser_init(&s_ctx->parser, on_inject_chat_msg, s_ctx);
    s_ctx->wifi_acquired = wifi_service_acquire();
    if (!s_ctx->wifi_acquired) {
        ESP_LOGW(TAG, "wifi_service_acquire failed; running offline");
        s_ctx->conn_state = YT_CONN_WIFI_FAILED;
    }

    youtube_client_start(s_ctx);
    ESP_LOGI(TAG, "app_youtube started (channels=%u wifi=%d ctx=%u B)",
             (unsigned)s_ctx->channels.count,
             s_ctx->wifi_acquired ? 1 : 0,
             (unsigned)sizeof(app_youtube_ctx_t));
    return true;
}

static void youtube_on_stop(void)
{
    if (s_ctx == NULL) {
        return;
    }
    shell_ui_close_keyboard();
    youtube_screens_stop_timer(s_ctx);
    youtube_client_stop(s_ctx);
    youtube_settings_destroy(s_ctx);
    youtube_chat_screen_destroy(s_ctx);
    youtube_list_screen_destroy(s_ctx);
    if (s_ctx->wifi_acquired) {
        wifi_service_release();
        s_ctx->wifi_acquired = false;
    }
    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_youtube stopped");
}

static void youtube_on_create_page(uint8_t page_index, lv_obj_t *parent)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0) {
        youtube_list_screen_create(s_ctx, parent);
    } else if (page_index == 1) {
        youtube_chat_screen_create(s_ctx, parent);
    }
}

static void youtube_on_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0) {
        youtube_list_screen_destroy(s_ctx);
    } else if (page_index == 1) {
        youtube_chat_screen_destroy(s_ctx);
    }
}

static void youtube_on_open_settings(lv_obj_t *parent)
{
    if (s_ctx != NULL) {
        youtube_settings_create(s_ctx, parent);
    }
}

static void youtube_on_close_settings(void)
{
    if (s_ctx != NULL) {
        youtube_settings_destroy(s_ctx);
    }
}

static bool youtube_wants_keep_screen_on(void)
{
    if (s_ctx == NULL) {
        return false;
    }
    return (s_ctx->active_channel[0] != '\0');
}

static const app_desc_t s_youtube_desc = {
    .id = "app_youtube",
    .name = "YouTube",
    .subtitle = "Chat Ao Vivo",
    .icon_symbol = LV_SYMBOL_PLAY,
    .accent_color_hex = 0xFF0033,
    .page_count = 2,
    .capture_touch_gestures = false,
    .on_start = youtube_on_start,
    .on_stop = youtube_on_stop,
    .on_create_page = youtube_on_create_page,
    .on_destroy_page = youtube_on_destroy_page,
    .on_open_settings = youtube_on_open_settings,
    .on_close_settings = youtube_on_close_settings,
    .on_orientation_changed = NULL,
    .wants_keep_screen_on = youtube_wants_keep_screen_on,
    .on_periodic_tick = NULL,
    .on_hid_event = NULL,
};

const app_desc_t *app_youtube_get_desc(void)
{
    return &s_youtube_desc;
}

bool app_youtube_is_running(void)
{
    return (s_ctx != NULL);
}

int app_youtube_get_feed_count(void)
{
    if (s_ctx == NULL) {
        return 0;
    }
    return (int)s_ctx->feed_count;
}

yt_font_size_t app_youtube_get_font_size(void)
{
    if (s_ctx == NULL) {
        return YT_FONT_MEDIUM;
    }
    return s_ctx->font_size;
}

bool app_youtube_inject_mock_json_chunk(const char *json_chunk, size_t len)
{
    if (s_ctx == NULL || json_chunk == NULL || len == 0) {
        return false;
    }
    youtube_chat_parser_feed(&s_ctx->parser, json_chunk, len);
    return true;
}
