#include "youtube_screens.h"

#include <stdio.h>
#include <string.h>

#if defined(PC_SIMULATOR)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static CRITICAL_SECTION s_cs;
static bool s_cs_inited = false;
static uint32_t s_mock_last_msg_ms = 0;
static uint32_t s_mock_msg_idx = 0;

static void ensure_cs(void)
{
    if (!s_cs_inited) {
        InitializeCriticalSection(&s_cs);
        s_cs_inited = true;
    }
}

void youtube_client_lock(void)
{
    ensure_cs();
    EnterCriticalSection(&s_cs);
}

void youtube_client_unlock(void)
{
    if (s_cs_inited) {
        LeaveCriticalSection(&s_cs);
    }
}

static void apply_mock_statuses(app_youtube_ctx_t *ctx)
{
    youtube_client_lock();
    for (uint8_t i = 0; i < ctx->channels.count; i++) {
        if (youtube_channel_equals_ci(ctx->channels.names[i], "@CazeTV")) {
            ctx->status[i] = YT_CHAN_OFFLINE;
        } else {
            ctx->status[i] = YT_CHAN_ONLINE;
        }
    }
    ctx->status_dirty = true;
    youtube_client_unlock();
}

void youtube_client_start(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    ensure_cs();
    s_mock_last_msg_ms = 0;
    s_mock_msg_idx = 0;
    apply_mock_statuses(ctx);
}

void youtube_client_stop(app_youtube_ctx_t *ctx)
{
    (void)ctx;
}

void youtube_client_select_channel(app_youtube_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) {
        return;
    }
    char clean[YT_MAX_CHANNEL_LEN];
    if (!youtube_sanitize_channel(channel, clean, sizeof(clean))) {
        return;
    }
    youtube_client_lock();
    snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
    ctx->q_head = 0;
    ctx->q_tail = 0;
    ctx->q_count = 0;
    ctx->seen_pos = 0;
    ctx->seen_count = 0;
    ctx->clear_feed_pending = true;
    ctx->conn_state = YT_CONN_CONNECTED;
    youtube_client_unlock();
    s_mock_last_msg_ms = 0;
}

void youtube_client_request_status_refresh(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    apply_mock_statuses(ctx);
}

void youtube_client_notify_channels_changed(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    youtube_client_lock();
    ctx->channels_dirty = true;
    youtube_client_unlock();
    youtube_client_request_status_refresh(ctx);
}

static void pc_on_parsed_msg(const yt_chat_msg_t *msg, void *user_data)
{
    youtube_client_push_msg((app_youtube_ctx_t *)user_data, msg);
}

void youtube_client_tick_mock(app_youtube_ctx_t *ctx, uint32_t now_ms)
{
    if (ctx == NULL || ctx->active_channel[0] == '\0') {
        return;
    }
    if (s_mock_last_msg_ms != 0 && (uint32_t)(now_ms - s_mock_last_msg_ms) < 1600U) {
        return;
    }
    s_mock_last_msg_ms = now_ms;

    static const char *const k_samples[4] = {
        "{\"liveChatTextMessageRenderer\":{\"id\":\"m1\",\"authorName\":{\"simpleText\":\"@LofiFan\"},\"message\":{\"runs\":[{\"text\":\"Salve chat! Transmissão muito boa\"}]}}}",
        "{\"liveChatTextMessageRenderer\":{\"id\":\"m2\",\"authorName\":{\"simpleText\":\"@ModBR\"},\"authorBadges\":[{\"liveChatAuthorBadgeRenderer\":{\"icon\":{\"iconType\":\"MODERATOR\"}}}],\"message\":{\"runs\":[{\"text\":\"Rodando liso no ESP32!\"}]}}}",
        "{\"liveChatPaidMessageRenderer\":{\"id\":\"m3\",\"authorName\":{\"simpleText\":\"@Apoiador\"},\"purchaseAmountText\":{\"simpleText\":\"R$ 10,00\"},\"message\":{\"runs\":[{\"text\":\"Valeu pelo conteúdo!\"}]}}}",
        "{\"liveChatTextMessageRenderer\":{\"id\":\"m4\",\"authorName\":{\"simpleText\":\"@Membro\"},\"authorBadges\":[{\"liveChatAuthorBadgeRenderer\":{\"customThumbnail\":{}}}],\"message\":{\"runs\":[{\"text\":\"Som excelente \"},{\"emoji\":{\"shortcuts\":[\":musical_note:\"]}}]}}}"
    };

    yt_chat_parser_t p;
    youtube_chat_parser_init(&p, pc_on_parsed_msg, ctx);
    const char *js = k_samples[s_mock_msg_idx % 4];
    youtube_chat_parser_feed(&p, js, strlen(js));
    s_mock_msg_idx++;
}

#elif defined(HOST_TESTING)

void youtube_client_lock(void) {}
void youtube_client_unlock(void) {}
void youtube_client_start(app_youtube_ctx_t *ctx) { (void)ctx; }
void youtube_client_stop(app_youtube_ctx_t *ctx) { (void)ctx; }
void youtube_client_select_channel(app_youtube_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) return;
    char clean[YT_MAX_CHANNEL_LEN];
    if (youtube_sanitize_channel(channel, clean, sizeof(clean))) {
        snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
        ctx->clear_feed_pending = true;
    }
}
void youtube_client_request_status_refresh(app_youtube_ctx_t *ctx) { (void)ctx; }
void youtube_client_notify_channels_changed(app_youtube_ctx_t *ctx) { (void)ctx; }
void youtube_client_tick_mock(app_youtube_ctx_t *ctx, uint32_t now_ms) { (void)ctx; (void)now_ms; }

#else /* ESP32 FreeRTOS + esp_http_client + esp_crt_bundle */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "wifi_service.h"

static const char *TAG = "yt_client";

static SemaphoreHandle_t s_mutex = NULL;
static volatile bool s_stop = false;
static volatile bool s_switch_req = false;
static volatile bool s_status_req = false;
static volatile bool s_task_done = true;

void youtube_client_lock(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

void youtube_client_unlock(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreGive(s_mutex);
    }
}

static void sleep_interruptible(uint32_t total_ms)
{
    uint32_t elapsed = 0;
    while (!s_stop && !s_switch_req && elapsed < total_ms) {
        vTaskDelay(pdMS_TO_TICKS(100));
        elapsed += 100;
    }
}

static void set_conn_state(app_youtube_ctx_t *ctx, yt_conn_state_t st)
{
    youtube_client_lock();
    ctx->conn_state = st;
    youtube_client_unlock();
}

static bool is_seen_or_record(app_youtube_ctx_t *ctx, uint32_t hash)
{
    bool dup = false;
    youtube_client_lock();
    for (uint8_t i = 0; i < ctx->seen_count; i++) {
        if (ctx->seen_hashes[i] == hash) {
            dup = true;
            break;
        }
    }
    if (!dup) {
        ctx->seen_hashes[ctx->seen_pos] = hash;
        ctx->seen_pos = (uint8_t)((ctx->seen_pos + 1U) % YT_SEEN_HASH_CAP);
        if (ctx->seen_count < YT_SEEN_HASH_CAP) {
            ctx->seen_count++;
        }
    }
    youtube_client_unlock();
    return dup;
}

static void on_stream_chat_msg(const yt_chat_msg_t *msg, void *user_data)
{
    app_youtube_ctx_t *ctx = (app_youtube_ctx_t *)user_data;
    if (ctx == NULL || msg == NULL) {
        return;
    }
    if (is_seen_or_record(ctx, msg->msg_hash)) {
        return;
    }
    youtube_client_push_msg(ctx, msg);
}

static yt_chan_status_t resolve_channel_live(app_youtube_ctx_t *ctx,
                                             const char *clean_channel,
                                             char *vid_out,
                                             size_t vid_sz)
{
    if (vid_out != NULL && vid_sz > 0) {
        vid_out[0] = '\0';
    }
    if (youtube_is_video_id(clean_channel, vid_out, vid_sz)) {
        return YT_CHAN_ONLINE;
    }

    int body_len = youtube_build_resolve_url_body(clean_channel,
                                                  ctx->client_ver[0] != '\0' ? ctx->client_ver : YT_DEFAULT_CLIENT_VER,
                                                  ctx->req_buf,
                                                  sizeof(ctx->req_buf));
    if (body_len <= 0) {
        return YT_CHAN_UNKNOWN;
    }

    esp_http_client_config_t cfg = {
        .url = YT_RESOLVE_URL_ENDPOINT,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 5000,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return YT_CHAN_UNKNOWN;
    }

    (void)esp_http_client_set_header(cli, "Content-Type", "application/json");
    (void)esp_http_client_set_header(cli, "Accept-Encoding", "identity");
    (void)esp_http_client_set_header(cli, "User-Agent", YT_USER_AGENT);

    yt_resolve_parser_t rp;
    youtube_resolve_parser_init(&rp);

    if (esp_http_client_open(cli, body_len) == ESP_OK) {
        if (esp_http_client_write(cli, ctx->req_buf, body_len) == body_len) {
            (void)esp_http_client_fetch_headers(cli);
            int code = esp_http_client_get_status_code(cli);
            if (code == 200) {
                while (!s_stop && !s_switch_req) {
                    int r = esp_http_client_read(cli, ctx->rx_buf, (int)sizeof(ctx->rx_buf));
                    if (r <= 0) {
                        break;
                    }
                    youtube_resolve_parser_feed(&rp, ctx->rx_buf, (size_t)r);
                }
            }
        }
    }

    (void)esp_http_client_close(cli);
    (void)esp_http_client_cleanup(cli);

    yt_chan_status_t st = youtube_resolve_parser_status(&rp);
    if (st == YT_CHAN_ONLINE && vid_out != NULL && vid_sz >= YT_VIDEO_ID_LEN) {
        memcpy(vid_out, rp.video_id, YT_VIDEO_ID_LEN);
    }
    return st;
}

static bool bootstrap_live_chat(app_youtube_ctx_t *ctx, const char *video_id)
{
    const char *ver_req = (ctx->client_ver[0] != '\0') ? ctx->client_ver : YT_DEFAULT_CLIENT_VER;
    int body_len = youtube_build_next_body(video_id, ver_req, ctx->req_buf, sizeof(ctx->req_buf));
    if (body_len <= 0) {
        return false;
    }

    esp_http_client_config_t cfg = {
        .url = YT_NEXT_ENDPOINT,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 10000,
        .buffer_size = 2048,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return false;
    }

    (void)esp_http_client_set_header(cli, "Content-Type", "application/json");
    (void)esp_http_client_set_header(cli, "Accept-Encoding", "identity");
    (void)esp_http_client_set_header(cli, "Accept-Language", "pt-BR,pt;q=0.9,en;q=0.8");
    (void)esp_http_client_set_header(cli, "User-Agent", YT_USER_AGENT);

    /* Keep bootstrap parser on heap briefly to avoid bloating ctx or stack */
    yt_bootstrap_parser_t *bp = (yt_bootstrap_parser_t *)calloc(1, sizeof(yt_bootstrap_parser_t));
    if (bp == NULL) {
        (void)esp_http_client_cleanup(cli);
        return false;
    }
    youtube_bootstrap_parser_init(bp);

    bool ok = false;
    int code = 0;
    size_t total_read = 0;
    int last_r = 0;
    esp_err_t open_err = esp_http_client_open(cli, body_len);
    if (open_err == ESP_OK) {
        if (esp_http_client_write(cli, ctx->req_buf, body_len) == body_len) {
            int hdr_len = esp_http_client_fetch_headers(cli);
            code = esp_http_client_get_status_code(cli);
            ESP_LOGI(TAG, "bootstrap /next v=%s HTTP %d hdr_len=%d", video_id, code, hdr_len);
            if (code == 200) {
                while (!s_stop && !s_switch_req) {
                    int r = esp_http_client_read(cli, ctx->rx_buf, (int)sizeof(ctx->rx_buf));
                    last_r = r;
                    if (r <= 0) {
                        break;
                    }
                    total_read += (size_t)r;
                    youtube_bootstrap_parser_feed(bp, ctx->rx_buf, (size_t)r);
                    /* Early stop as soon as initial liveChatRenderer reload token (>= 100 chars) is found */
                    if (bp->reload_count >= 1) {
                        break;
                    }
                }
            }
        } else {
            ESP_LOGW(TAG, "bootstrap /next write failed");
        }
    } else {
        ESP_LOGW(TAG, "bootstrap /next open failed: %s", esp_err_to_name(open_err));
    }

    (void)esp_http_client_close(cli);
    (void)esp_http_client_cleanup(cli);

    const char *cont = youtube_bootstrap_get_continuation(bp);
    const char *ver = youtube_bootstrap_get_client_ver(bp);
    ESP_LOGI(TAG, "bootstrap done v=%s read=%u last_r=%d reloads=%u has_cont=%d",
             video_id, (unsigned)total_read, last_r, (unsigned)bp->reload_count,
             (cont != NULL && cont[0] != '\0') ? 1 : 0);
    if (cont != NULL && cont[0] != '\0') {
        snprintf(ctx->cont_buf, sizeof(ctx->cont_buf), "%s", cont);
        snprintf(ctx->client_ver, sizeof(ctx->client_ver), "%s", ver);
        ok = true;
    }
    free(bp);
    return ok;
}

static void refresh_all_statuses(app_youtube_ctx_t *ctx)
{
    yt_channel_list_t snap;
    youtube_client_lock();
    snap = ctx->channels;
    s_status_req = false;
    youtube_client_unlock();

    for (uint8_t i = 0; i < snap.count && !s_stop && !s_switch_req; i++) {
        char vid[YT_VIDEO_ID_LEN];
        yt_chan_status_t st = resolve_channel_live(ctx, snap.names[i], vid, sizeof(vid));
        youtube_client_lock();
        for (uint8_t j = 0; j < ctx->channels.count; j++) {
            if (youtube_channel_equals_ci(ctx->channels.names[j], snap.names[i])) {
                ctx->status[j] = st;
                ctx->status_dirty = true;
                break;
            }
        }
        youtube_client_unlock();
    }
}

static void youtube_client_task(void *arg)
{
    app_youtube_ctx_t *ctx = (app_youtube_ctx_t *)arg;
    uint32_t backoff_ms = 2000;

    while (!s_stop) {
        if (!wifi_service_is_connected()) {
            set_conn_state(ctx, YT_CONN_WIFI_CONNECTING);
            if (!wifi_service_connect_known_networks(8000)) {
                set_conn_state(ctx, YT_CONN_WIFI_FAILED);
                sleep_interruptible(5000);
                continue;
            }
        }

        if (s_status_req) {
            refresh_all_statuses(ctx);
        }

        char chan[YT_MAX_CHANNEL_LEN] = {0};
        youtube_client_lock();
        snprintf(chan, sizeof(chan), "%s", ctx->active_channel);
        s_switch_req = false;
        youtube_client_unlock();

        if (chan[0] == '\0') {
            youtube_client_lock();
            if (ctx->conn_state != YT_CONN_IDLE) {
                ctx->conn_state = YT_CONN_IDLE;
            }
            youtube_client_unlock();
            vTaskDelay(pdMS_TO_TICKS(150));
            continue;
        }

        set_conn_state(ctx, YT_CONN_CONNECTING);

        char vid[YT_VIDEO_ID_LEN] = {0};
        yt_chan_status_t live_st = resolve_channel_live(ctx, chan, vid, sizeof(vid));
        if (s_stop || s_switch_req) {
            continue;
        }
        if (live_st != YT_CHAN_ONLINE || vid[0] == '\0') {
            ESP_LOGI(TAG, "Channel %s not live (st=%d)", chan, (int)live_st);
            set_conn_state(ctx, YT_CONN_OFFLINE);
            sleep_interruptible(10000);
            continue;
        }

        if (!bootstrap_live_chat(ctx, vid)) {
            if (s_stop || s_switch_req) {
                continue;
            }
            ESP_LOGW(TAG, "Failed to extract live chat continuation for %s (v=%s)", chan, vid);
            set_conn_state(ctx, YT_CONN_OFFLINE);
            sleep_interruptible(10000);
            continue;
        }

        ESP_LOGI(TAG, "Bootstrapped YouTube chat for %s (v=%s, ver=%s)", chan, vid, ctx->client_ver);

        esp_http_client_config_t cfg = {
            .url = YT_GET_CHAT_ENDPOINT,
            .method = HTTP_METHOD_POST,
            .timeout_ms = 5000,
            .buffer_size = 2048,
            .buffer_size_tx = 2048,
            .keep_alive_enable = true,
            .crt_bundle_attach = esp_crt_bundle_attach,
        };
        esp_http_client_handle_t cli = esp_http_client_init(&cfg);
        if (cli == NULL) {
            set_conn_state(ctx, YT_CONN_RECONNECTING);
            sleep_interruptible(backoff_ms);
            continue;
        }

        (void)esp_http_client_set_header(cli, "Content-Type", "application/json");
        (void)esp_http_client_set_header(cli, "Accept-Encoding", "identity");
        (void)esp_http_client_set_header(cli, "Accept-Language", "pt-BR,pt;q=0.9,en;q=0.8");
        (void)esp_http_client_set_header(cli, "User-Agent", YT_USER_AGENT);

        backoff_ms = 2000;
        while (!s_stop && !s_switch_req) {
            int body_len = youtube_build_get_chat_body(ctx->cont_buf, ctx->client_ver,
                                                       ctx->req_buf, sizeof(ctx->req_buf));
            if (body_len <= 0) {
                break;
            }

            youtube_chat_parser_init(&ctx->parser, on_stream_chat_msg, ctx);

            esp_err_t err = esp_http_client_open(cli, body_len);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "get_live_chat open failed: %s", esp_err_to_name(err));
                break;
            }
            if (esp_http_client_write(cli, ctx->req_buf, body_len) != body_len) {
                ESP_LOGW(TAG, "get_live_chat write failed");
                break;
            }
            (void)esp_http_client_fetch_headers(cli);
            int code = esp_http_client_get_status_code(cli);
            if (code != 200) {
                ESP_LOGW(TAG, "get_live_chat HTTP %d", code);
                break;
            }

            size_t poll_bytes = 0;
            while (!s_stop && !s_switch_req) {
                int r = esp_http_client_read(cli, ctx->rx_buf, (int)sizeof(ctx->rx_buf));
                if (r <= 0) {
                    break;
                }
                poll_bytes += (size_t)r;
                youtube_chat_parser_feed(&ctx->parser, ctx->rx_buf, (size_t)r);
            }

            if (s_stop || s_switch_req) {
                break;
            }
            if (!ctx->parser.has_next_cont) {
                ESP_LOGW(TAG, "get_live_chat missing next continuation (read=%u msgs=%u)",
                         (unsigned)poll_bytes, (unsigned)ctx->parser.msg_seq);
                break;
            }

            snprintf(ctx->cont_buf, sizeof(ctx->cont_buf), "%s", ctx->parser.next_cont);
            set_conn_state(ctx, YT_CONN_CONNECTED);
            uint32_t wait_ms = youtube_clamp_poll_ms(ctx->parser.timeout_ms);
            ESP_LOGI(TAG, "poll ok: read=%u msgs=%u next_wait=%u ms",
                     (unsigned)poll_bytes, (unsigned)ctx->parser.msg_seq, (unsigned)wait_ms);
            sleep_interruptible(wait_ms);
        }

        (void)esp_http_client_close(cli);
        (void)esp_http_client_cleanup(cli);

        if (!s_stop && !s_switch_req) {
            set_conn_state(ctx, YT_CONN_RECONNECTING);
            sleep_interruptible(backoff_ms);
            backoff_ms = (backoff_ms < 10000) ? (backoff_ms + 3000) : 10000;
        }
    }

    s_task_done = true;
    ESP_LOGI(TAG, "youtube_client_task stopped");
    vTaskDelete(NULL);
}

void youtube_client_start(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (s_mutex == NULL) {
        s_mutex = xSemaphoreCreateMutex();
    }
    snprintf(ctx->client_ver, sizeof(ctx->client_ver), "%s", YT_DEFAULT_CLIENT_VER);
    s_stop = false;
    s_switch_req = false;
    s_status_req = true;
    s_task_done = false;
    if (xTaskCreate(youtube_client_task, "yt_client", 6144, ctx, 3, NULL) != pdPASS) {
        s_task_done = true;
        ESP_LOGE(TAG, "Failed creating yt_client task");
    }
}

void youtube_client_stop(app_youtube_ctx_t *ctx)
{
    (void)ctx;
    s_stop = true;
    for (int i = 0; i < 80 && !s_task_done; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s_mutex != NULL) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }
}

void youtube_client_select_channel(app_youtube_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) {
        return;
    }
    char clean[YT_MAX_CHANNEL_LEN];
    if (!youtube_sanitize_channel(channel, clean, sizeof(clean))) {
        return;
    }
    youtube_client_lock();
    snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
    ctx->q_head = 0;
    ctx->q_tail = 0;
    ctx->q_count = 0;
    ctx->seen_pos = 0;
    ctx->seen_count = 0;
    ctx->clear_feed_pending = true;
    ctx->conn_state = YT_CONN_CONNECTING;
    s_switch_req = true;
    youtube_client_unlock();
}

void youtube_client_request_status_refresh(app_youtube_ctx_t *ctx)
{
    (void)ctx;
    s_status_req = true;
}

void youtube_client_notify_channels_changed(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    youtube_client_lock();
    ctx->channels_dirty = true;
    youtube_client_unlock();
    s_status_req = true;
}

void youtube_client_tick_mock(app_youtube_ctx_t *ctx, uint32_t now_ms)
{
    (void)ctx; (void)now_ms;
}

#endif

void youtube_client_reset_dedup(app_youtube_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    youtube_client_lock();
    ctx->seen_pos = 0;
    ctx->seen_count = 0;
    youtube_client_unlock();
}

void youtube_client_push_msg(app_youtube_ctx_t *ctx, const yt_chat_msg_t *msg)
{
    if (ctx == NULL || msg == NULL) {
        return;
    }
    youtube_client_lock();
    if (ctx->q_count == YT_MSG_QUEUE_CAP) {
        ctx->q_head = (uint8_t)((ctx->q_head + 1U) % YT_MSG_QUEUE_CAP);
        ctx->q_count--;
    }
    ctx->queue[ctx->q_tail] = *msg;
    ctx->q_tail = (uint8_t)((ctx->q_tail + 1U) % YT_MSG_QUEUE_CAP);
    ctx->q_count++;
    youtube_client_unlock();
}

bool youtube_client_pop_msg(app_youtube_ctx_t *ctx, yt_chat_msg_t *out)
{
    if (ctx == NULL || out == NULL) {
        return false;
    }
    bool ok = false;
    youtube_client_lock();
    if (ctx->q_count > 0) {
        *out = ctx->queue[ctx->q_head];
        ctx->q_head = (uint8_t)((ctx->q_head + 1U) % YT_MSG_QUEUE_CAP);
        ctx->q_count--;
        ok = true;
    }
    youtube_client_unlock();
    return ok;
}
