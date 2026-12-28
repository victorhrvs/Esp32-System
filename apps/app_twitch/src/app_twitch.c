#include "app_twitch.h"
#include "twitch_screens.h"
#include "wifi_service.h"
#include "shell_ui.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "app_twitch";

static app_twitch_ctx_t *s_ctx = NULL;

static bool twitch_on_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = (app_twitch_ctx_t *)calloc(1, sizeof(app_twitch_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Failed to allocate app_twitch context");
        return false;
    }

    s_ctx->api = api;
    (void)twitch_storage_load(&s_ctx->channels);
    s_ctx->font_size = twitch_storage_load_font_size();
    s_ctx->wifi_acquired = wifi_service_acquire();
    if (!s_ctx->wifi_acquired) {
        ESP_LOGW(TAG, "wifi_service_acquire failed; running offline");
        s_ctx->conn_state = TWITCH_CONN_WIFI_FAILED;
    }

    twitch_client_start(s_ctx);
    ESP_LOGI(TAG, "app_twitch started (channels=%u wifi=%d)",
             (unsigned)s_ctx->channels.count,
             s_ctx->wifi_acquired ? 1 : 0);
    return true;
}

static void twitch_on_stop(void)
{
    if (s_ctx == NULL) {
        return;
    }
    shell_ui_close_keyboard();
    twitch_screens_stop_timer(s_ctx);
    twitch_client_stop(s_ctx);
    twitch_settings_destroy(s_ctx);
    twitch_chat_screen_destroy(s_ctx);
    twitch_list_screen_destroy(s_ctx);
    if (s_ctx->wifi_acquired) {
        wifi_service_release();
        s_ctx->wifi_acquired = false;
    }
    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_twitch stopped");
}

static void twitch_on_create_page(uint8_t page_index, lv_obj_t *parent)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0) {
        twitch_list_screen_create(s_ctx, parent);
    } else if (page_index == 1) {
        twitch_chat_screen_create(s_ctx, parent);
    }
}

static void twitch_on_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0) {
        twitch_list_screen_destroy(s_ctx);
    } else if (page_index == 1) {
        twitch_chat_screen_destroy(s_ctx);
    }
}

static void twitch_on_open_settings(lv_obj_t *parent)
{
    if (s_ctx != NULL) {
        twitch_settings_create(s_ctx, parent);
    }
}

static void twitch_on_close_settings(void)
{
    if (s_ctx != NULL) {
        twitch_settings_destroy(s_ctx);
    }
}

static bool twitch_wants_keep_screen_on(void)
{
    if (s_ctx == NULL) {
        return false;
    }
    return (s_ctx->active_channel[0] != '\0');
}

static const app_desc_t s_twitch_desc = {
    .id = "app_twitch",
    .name = "Twitch",
    .subtitle = "Chat Ao Vivo",
    .icon_symbol = LV_SYMBOL_VIDEO,
    .accent_color_hex = 0x9146FF,
    .page_count = 2,
    .capture_touch_gestures = false,
    .on_start = twitch_on_start,
    .on_stop = twitch_on_stop,
    .on_create_page = twitch_on_create_page,
    .on_destroy_page = twitch_on_destroy_page,
    .on_open_settings = twitch_on_open_settings,
    .on_close_settings = twitch_on_close_settings,
    .on_orientation_changed = NULL,
    .wants_keep_screen_on = twitch_wants_keep_screen_on,
    .on_periodic_tick = NULL,
    .on_hid_event = NULL,
};

const app_desc_t *app_twitch_get_desc(void)
{
    return &s_twitch_desc;
}

bool app_twitch_is_running(void)
{
    return (s_ctx != NULL);
}

int app_twitch_get_feed_count(void)
{
    if (s_ctx == NULL) {
        return 0;
    }
    return (int)s_ctx->feed_count;
}

twitch_font_size_t app_twitch_get_font_size(void)
{
    if (s_ctx == NULL) {
        return TWITCH_FONT_MEDIUM;
    }
    return s_ctx->font_size;
}

bool app_twitch_inject_mock_irc_line(const char *line)
{
    if (s_ctx == NULL || line == NULL) {
        return false;
    }
    twitch_irc_event_t ev;
    if (!twitch_parse_line(line, &ev) || ev.type != TWITCH_IRC_EV_CHAT) {
        return false;
    }
    twitch_client_push_msg(s_ctx, &ev.chat);
    return true;
}
