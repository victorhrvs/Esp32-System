#include "twitch_screens.h"

#include <stdio.h>
#include <string.h>

#if defined(PC_SIMULATOR)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include "esp_log.h"

static const char *TAG = "twitch_client";

static CRITICAL_SECTION s_cs;
static bool s_cs_inited = false;
static volatile bool s_stop = false;
static volatile bool s_running = false;
static volatile bool s_switch_req = false;
static volatile bool s_status_req = false;
static SOCKET s_sock = INVALID_SOCKET;
static HANDLE s_thread = NULL;
static uint32_t s_mock_last_msg_ms = 0;
static uint32_t s_mock_msg_idx = 0;

static void ensure_cs(void)
{
    if (!s_cs_inited) {
        InitializeCriticalSection(&s_cs);
        s_cs_inited = true;
    }
}

void twitch_client_lock(void)
{
    ensure_cs();
    EnterCriticalSection(&s_cs);
}

void twitch_client_unlock(void)
{
    if (s_cs_inited) {
        LeaveCriticalSection(&s_cs);
    }
}

static void close_sock_locked(void)
{
    if (s_sock != INVALID_SOCKET) {
        SOCKET s = s_sock;
        s_sock = INVALID_SOCKET;
        shutdown(s, SD_BOTH);
        closesocket(s);
    }
}

static DWORD WINAPI pc_irc_thread_fn(LPVOID arg)
{
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)arg;
    WSADATA wsa;
    bool wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    if (!wsa_ok) {
        twitch_client_lock();
        ctx->conn_state = TWITCH_CONN_WIFI_FAILED;
        twitch_client_unlock();
        s_running = false;
        return 0;
    }

    char line_buf[1024];
    size_t line_len = 0;
    char rx_buf[512];

    while (!s_stop) {
        char chan[TWITCH_MAX_CHANNEL_LEN] = {0};
        twitch_client_lock();
        snprintf(chan, sizeof(chan), "%s", ctx->active_channel);
        s_switch_req = false;
        twitch_client_unlock();

        if (chan[0] == '\0') {
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_IDLE;
            twitch_client_unlock();
            Sleep(200);
            continue;
        }

        twitch_client_lock();
        ctx->conn_state = TWITCH_CONN_IRC_CONNECTING;
        twitch_client_unlock();

        struct addrinfo hints;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo *res = NULL;
        if (getaddrinfo(TWITCH_IRC_HOST, TWITCH_IRC_PORT_STR, &hints, &res) != 0 || res == NULL) {
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
            twitch_client_unlock();
            Sleep(2000);
            continue;
        }

        SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (s == INVALID_SOCKET || connect(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
            if (s != INVALID_SOCKET) closesocket(s);
            freeaddrinfo(res);
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
            twitch_client_unlock();
            Sleep(2000);
            continue;
        }
        freeaddrinfo(res);

        DWORD rcv_to = 500;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));

        twitch_client_lock();
        s_sock = s;
        twitch_client_unlock();

        char login[256];
        int llen = twitch_build_login_sequence(chan, GetTickCount(), login, sizeof(login));
        if (llen > 0) {
            (void)send(s, login, llen, 0);
        }

        line_len = 0;
        while (!s_stop && !s_switch_req) {
            int n = recv(s, rx_buf, sizeof(rx_buf), 0);
            if (n > 0) {
                for (int i = 0; i < n; i++) {
                    char c = rx_buf[i];
                    if (c == '\n') {
                        line_buf[line_len] = '\0';
                        twitch_irc_event_t ev;
                        if (twitch_parse_line(line_buf, &ev)) {
                            if (ev.type == TWITCH_IRC_EV_PING) {
                                (void)send(s, ev.pong_line, (int)strlen(ev.pong_line), 0);
                            } else if (ev.type == TWITCH_IRC_EV_JOINED) {
                                twitch_client_lock();
                                ctx->conn_state = TWITCH_CONN_IRC_CONNECTED;
                                twitch_client_unlock();
                            } else if (ev.type == TWITCH_IRC_EV_CHAT) {
                                twitch_client_push_msg(ctx, &ev.chat);
                            }
                        }
                        line_len = 0;
                    } else if (c != '\r' && line_len + 1 < sizeof(line_buf)) {
                        line_buf[line_len++] = c;
                    }
                }
            } else if (n == 0) {
                break;
            } else {
                int werr = WSAGetLastError();
                if (werr != WSAETIMEDOUT) {
                    break;
                }
            }
        }

        twitch_client_lock();
        close_sock_locked();
        if (!s_stop && !s_switch_req) {
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
        }
        twitch_client_unlock();

        if (!s_stop && !s_switch_req) {
            Sleep(2000);
        }
    }

    WSACleanup();
    s_running = false;
    ESP_LOGI(TAG, "PC Winsock IRC thread exited");
    return 0;
}

static void apply_mock_statuses(app_twitch_ctx_t *ctx)
{
    twitch_client_lock();
    for (uint8_t i = 0; i < ctx->channels.count; i++) {
        if (strcmp(ctx->channels.names[i], "cellbit") == 0) {
            ctx->status[i] = TWITCH_CHAN_OFFLINE;
        } else {
            ctx->status[i] = TWITCH_CHAN_ONLINE;
        }
    }
    ctx->status_dirty = true;
    s_status_req = false;
    twitch_client_unlock();
}

void twitch_client_start(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    ensure_cs();
    s_stop = false;
    s_switch_req = false;
    s_mock_last_msg_ms = 0;
    s_mock_msg_idx = 0;

    if (ctx->pc_real_irc) {
        if (!s_running) {
            s_running = true;
            s_thread = CreateThread(NULL, 0, pc_irc_thread_fn, ctx, 0, NULL);
            if (s_thread == NULL) {
                s_running = false;
            }
        }
    } else {
        apply_mock_statuses(ctx);
    }
}

void twitch_client_stop(app_twitch_ctx_t *ctx)
{
    (void)ctx;
    s_stop = true;
    twitch_client_lock();
    close_sock_locked();
    twitch_client_unlock();
    if (s_thread != NULL) {
        WaitForSingleObject(s_thread, 2500);
        CloseHandle(s_thread);
        s_thread = NULL;
    }
    s_running = false;
}

void twitch_client_set_pc_real_irc(app_twitch_ctx_t *ctx, bool real_irc)
{
    if (ctx == NULL || ctx->pc_real_irc == real_irc) {
        return;
    }
    twitch_client_stop(ctx);
    twitch_client_lock();
    ctx->pc_real_irc = real_irc;
    ctx->conn_state = real_irc ? TWITCH_CONN_IDLE : TWITCH_CONN_IRC_CONNECTED;
    twitch_client_unlock();
    twitch_client_start(ctx);
}

void twitch_client_select_channel(app_twitch_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) {
        return;
    }
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (!twitch_sanitize_channel(channel, clean, sizeof(clean))) {
        return;
    }
    twitch_client_lock();
    snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
    ctx->q_head = 0;
    ctx->q_tail = 0;
    ctx->q_count = 0;
    ctx->clear_feed_pending = true;
    s_switch_req = true;
    if (ctx->pc_real_irc) {
        ctx->conn_state = TWITCH_CONN_IRC_CONNECTING;
        close_sock_locked();
    } else {
        ctx->conn_state = TWITCH_CONN_IRC_CONNECTED;
    }
    twitch_client_unlock();
    s_mock_last_msg_ms = 0;
}

void twitch_client_request_status_refresh(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (!ctx->pc_real_irc) {
        apply_mock_statuses(ctx);
    } else {
        s_status_req = true;
    }
}

void twitch_client_notify_channels_changed(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    twitch_client_lock();
    ctx->channels_dirty = true;
    twitch_client_unlock();
    twitch_client_request_status_refresh(ctx);
}

void twitch_client_tick_mock(app_twitch_ctx_t *ctx, uint32_t now_ms)
{
    if (ctx == NULL || ctx->pc_real_irc) {
        return;
    }
    if (ctx->active_channel[0] == '\0') {
        return;
    }
    if (s_mock_last_msg_ms != 0 && (uint32_t)(now_ms - s_mock_last_msg_ms) < 1600U) {
        return;
    }
    s_mock_last_msg_ms = now_ms;

    static const char *const k_samples[4] = {
        "@color=#9146FF;display-name=GaulesFan :gaulesfan!u@tmi.twitch.tv PRIVMSG #ch :Salve chat! Stream top hoje",
        "@color=#00E676;display-name=MariaBR :mariabr!u@tmi.twitch.tv PRIVMSG #ch :Rodando lisinho no ESP32-C6",
        "@color=;display-name=SemCor :semcor!u@tmi.twitch.tv PRIVMSG #ch :Tag color vazia usa branco #EFEFF1",
        "@color=#FF6B35;display-name=DevAuto :devauto!u@tmi.twitch.tv PRIVMSG #ch :Que jogada absurda!"
    };
    twitch_irc_event_t ev;
    if (twitch_parse_line(k_samples[s_mock_msg_idx % 4], &ev) && ev.type == TWITCH_IRC_EV_CHAT) {
        twitch_client_push_msg(ctx, &ev.chat);
    }
    s_mock_msg_idx++;
}

#elif defined(HOST_TESTING)

void twitch_client_lock(void) {}
void twitch_client_unlock(void) {}
void twitch_client_start(app_twitch_ctx_t *ctx) { (void)ctx; }
void twitch_client_stop(app_twitch_ctx_t *ctx) { (void)ctx; }
void twitch_client_set_pc_real_irc(app_twitch_ctx_t *ctx, bool real_irc)
{
    if (ctx != NULL) ctx->pc_real_irc = real_irc;
}
void twitch_client_select_channel(app_twitch_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) return;
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (twitch_sanitize_channel(channel, clean, sizeof(clean))) {
        snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
        ctx->clear_feed_pending = true;
    }
}
void twitch_client_request_status_refresh(app_twitch_ctx_t *ctx) { (void)ctx; }
void twitch_client_notify_channels_changed(app_twitch_ctx_t *ctx) { (void)ctx; }
void twitch_client_tick_mock(app_twitch_ctx_t *ctx, uint32_t now_ms) { (void)ctx; (void)now_ms; }

#else /* ESP32 FreeRTOS + lwIP + esp_http_client */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_random.h"
#include "esp_log.h"
#include "wifi_service.h"

static const char *TAG = "twitch_client";

static SemaphoreHandle_t s_mutex = NULL;
static volatile bool s_stop = false;
static volatile bool s_switch_req = false;
static volatile bool s_status_req = false;
static volatile bool s_task_done = true;
static int s_sock = -1;

void twitch_client_lock(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

void twitch_client_unlock(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreGive(s_mutex);
    }
}

static void close_sock_locked(void)
{
    if (s_sock >= 0) {
        int fd = s_sock;
        s_sock = -1;
        (void)shutdown(fd, SHUT_RDWR);
        (void)close(fd);
    }
}

static twitch_chan_status_t fetch_channel_uptime(const char *channel)
{
    char url[96];
    snprintf(url, sizeof(url), "https://decapi.me/twitch/uptime/%s", channel);

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 4000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return TWITCH_CHAN_UNKNOWN;
    }

    twitch_chan_status_t st = TWITCH_CHAN_UNKNOWN;
    if (esp_http_client_open(cli, 0) == ESP_OK) {
        int content_len = esp_http_client_fetch_headers(cli);
        (void)content_len;
        int code = esp_http_client_get_status_code(cli);
        char buf[128] = {0};
        int r = esp_http_client_read(cli, buf, sizeof(buf) - 1);
        if (code == 200 && r > 0) {
            buf[r] = '\0';
            st = twitch_parse_decapi_uptime(buf);
        }
    }
    (void)esp_http_client_close(cli);
    (void)esp_http_client_cleanup(cli);
    return st;
}

static void sleep_interruptible(uint32_t total_ms)
{
    uint32_t elapsed = 0;
    while (!s_stop && !s_switch_req && elapsed < total_ms) {
        vTaskDelay(pdMS_TO_TICKS(100));
        elapsed += 100;
    }
}

static void refresh_all_statuses(app_twitch_ctx_t *ctx)
{
    twitch_channel_list_t snap;
    twitch_client_lock();
    snap = ctx->channels;
    s_status_req = false;
    twitch_client_unlock();

    for (uint8_t i = 0; i < snap.count && !s_stop && !s_switch_req; i++) {
        twitch_chan_status_t st = fetch_channel_uptime(snap.names[i]);
        twitch_client_lock();
        for (uint8_t j = 0; j < ctx->channels.count; j++) {
            if (strcmp(ctx->channels.names[j], snap.names[i]) == 0) {
                ctx->status[j] = st;
                ctx->status_dirty = true;
                break;
            }
        }
        twitch_client_unlock();
    }
}

static void twitch_irc_task(void *arg)
{
    app_twitch_ctx_t *ctx = (app_twitch_ctx_t *)arg;
    char line_buf[1024];
    char rx_buf[512];
    uint32_t backoff_ms = 2000;

    while (!s_stop) {
        if (!wifi_service_is_connected()) {
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_WIFI_CONNECTING;
            twitch_client_unlock();

            if (!wifi_service_connect_known_networks(8000)) {
                twitch_client_lock();
                ctx->conn_state = TWITCH_CONN_WIFI_FAILED;
                twitch_client_unlock();
                sleep_interruptible(5000);
                continue;
            }
        }

        if (s_status_req) {
            refresh_all_statuses(ctx);
        }

        char chan[TWITCH_MAX_CHANNEL_LEN] = {0};
        twitch_client_lock();
        snprintf(chan, sizeof(chan), "%s", ctx->active_channel);
        s_switch_req = false;
        twitch_client_unlock();

        if (chan[0] == '\0') {
            twitch_client_lock();
            if (ctx->conn_state != TWITCH_CONN_IDLE) {
                ctx->conn_state = TWITCH_CONN_IDLE;
            }
            twitch_client_unlock();
            vTaskDelay(pdMS_TO_TICKS(150));
            continue;
        }

        twitch_client_lock();
        ctx->conn_state = TWITCH_CONN_IRC_CONNECTING;
        twitch_client_unlock();

        struct addrinfo hints;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo *res = NULL;
        int gai = getaddrinfo(TWITCH_IRC_HOST, TWITCH_IRC_PORT_STR, &hints, &res);
        if (gai != 0 || res == NULL) {
            ESP_LOGW(TAG, "DNS failed for %s (rc=%d)", TWITCH_IRC_HOST, gai);
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
            twitch_client_unlock();
            sleep_interruptible(backoff_ms);
            backoff_ms = (backoff_ms < 10000) ? (backoff_ms + 3000) : 10000;
            continue;
        }

        int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (fd < 0 || connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
            ESP_LOGW(TAG, "TCP connect failed to %s:%s", TWITCH_IRC_HOST, TWITCH_IRC_PORT_STR);
            if (fd >= 0) (void)close(fd);
            freeaddrinfo(res);
            twitch_client_lock();
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
            twitch_client_unlock();
            sleep_interruptible(backoff_ms);
            backoff_ms = (backoff_ms < 10000) ? (backoff_ms + 3000) : 10000;
            continue;
        }
        freeaddrinfo(res);

        struct timeval tv = {.tv_sec = 0, .tv_usec = 500000};
        (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

        twitch_client_lock();
        s_sock = fd;
        twitch_client_unlock();

        char login[256];
        int llen = twitch_build_login_sequence(chan, esp_random(), login, sizeof(login));
        if (llen > 0 && send(fd, login, (size_t)llen, 0) > 0) {
            ESP_LOGI(TAG, "IRC login sent for #%s", chan);
        }

        backoff_ms = 2000;
        size_t line_len = 0;

        while (!s_stop && !s_switch_req) {
            int n = recv(fd, rx_buf, sizeof(rx_buf), 0);
            if (n > 0) {
                for (int i = 0; i < n; i++) {
                    char c = rx_buf[i];
                    if (c == '\n') {
                        line_buf[line_len] = '\0';
                        twitch_irc_event_t ev;
                        if (twitch_parse_line(line_buf, &ev)) {
                            if (ev.type == TWITCH_IRC_EV_PING) {
                                (void)send(fd, ev.pong_line, strlen(ev.pong_line), 0);
                            } else if (ev.type == TWITCH_IRC_EV_JOINED) {
                                twitch_client_lock();
                                ctx->conn_state = TWITCH_CONN_IRC_CONNECTED;
                                twitch_client_unlock();
                            } else if (ev.type == TWITCH_IRC_EV_CHAT) {
                                twitch_client_push_msg(ctx, &ev.chat);
                            }
                        }
                        line_len = 0;
                    } else if (c != '\r' && line_len + 1 < sizeof(line_buf)) {
                        line_buf[line_len++] = c;
                    }
                }
            } else if (n == 0) {
                ESP_LOGW(TAG, "IRC server closed connection");
                break;
            } else {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    ESP_LOGW(TAG, "IRC recv error errno=%d", errno);
                    break;
                }
            }
        }

        twitch_client_lock();
        close_sock_locked();
        if (!s_stop && !s_switch_req) {
            ctx->conn_state = TWITCH_CONN_IRC_RECONNECTING;
        }
        twitch_client_unlock();

        if (!s_stop && !s_switch_req) {
            sleep_interruptible(backoff_ms);
        }
    }

    twitch_client_lock();
    close_sock_locked();
    twitch_client_unlock();
    s_task_done = true;
    ESP_LOGI(TAG, "twitch_irc_task stopped");
    vTaskDelete(NULL);
}

void twitch_client_start(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (s_mutex == NULL) {
        s_mutex = xSemaphoreCreateMutex();
    }
    s_stop = false;
    s_switch_req = false;
    s_status_req = true;
    s_task_done = false;
    if (xTaskCreate(twitch_irc_task, "twitch_irc", 6144, ctx, 3, NULL) != pdPASS) {
        s_task_done = true;
        ESP_LOGE(TAG, "Failed creating twitch_irc task");
    }
}

void twitch_client_stop(app_twitch_ctx_t *ctx)
{
    (void)ctx;
    s_stop = true;
    twitch_client_lock();
    close_sock_locked();
    twitch_client_unlock();

    for (int i = 0; i < 40 && !s_task_done; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s_mutex != NULL) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }
}

void twitch_client_set_pc_real_irc(app_twitch_ctx_t *ctx, bool real_irc)
{
    (void)ctx; (void)real_irc;
}

void twitch_client_select_channel(app_twitch_ctx_t *ctx, const char *channel)
{
    if (ctx == NULL || channel == NULL) {
        return;
    }
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (!twitch_sanitize_channel(channel, clean, sizeof(clean))) {
        return;
    }
    twitch_client_lock();
    snprintf(ctx->active_channel, sizeof(ctx->active_channel), "%s", clean);
    ctx->q_head = 0;
    ctx->q_tail = 0;
    ctx->q_count = 0;
    ctx->clear_feed_pending = true;
    ctx->conn_state = TWITCH_CONN_IRC_CONNECTING;
    s_switch_req = true;
    close_sock_locked();
    twitch_client_unlock();
}

void twitch_client_request_status_refresh(app_twitch_ctx_t *ctx)
{
    (void)ctx;
    s_status_req = true;
}

void twitch_client_notify_channels_changed(app_twitch_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    twitch_client_lock();
    ctx->channels_dirty = true;
    twitch_client_unlock();
    s_status_req = true;
}

void twitch_client_tick_mock(app_twitch_ctx_t *ctx, uint32_t now_ms)
{
    (void)ctx; (void)now_ms;
}

#endif

void twitch_client_push_msg(app_twitch_ctx_t *ctx, const twitch_chat_msg_t *msg)
{
    if (ctx == NULL || msg == NULL) {
        return;
    }
    twitch_client_lock();
    if (ctx->q_count == TWITCH_MSG_QUEUE_CAP) {
        ctx->q_head = (uint8_t)((ctx->q_head + 1U) % TWITCH_MSG_QUEUE_CAP);
        ctx->q_count--;
    }
    ctx->queue[ctx->q_tail] = *msg;
    ctx->q_tail = (uint8_t)((ctx->q_tail + 1U) % TWITCH_MSG_QUEUE_CAP);
    ctx->q_count++;
    twitch_client_unlock();
}

bool twitch_client_pop_msg(app_twitch_ctx_t *ctx, twitch_chat_msg_t *out)
{
    if (ctx == NULL || out == NULL) {
        return false;
    }
    bool ok = false;
    twitch_client_lock();
    if (ctx->q_count > 0) {
        *out = ctx->queue[ctx->q_head];
        ctx->q_head = (uint8_t)((ctx->q_head + 1U) % TWITCH_MSG_QUEUE_CAP);
        ctx->q_count--;
        ok = true;
    }
    twitch_client_unlock();
    return ok;
}
