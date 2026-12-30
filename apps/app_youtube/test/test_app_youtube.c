#include <stdio.h>
#include <string.h>
#include "unity.h"
#include "app_youtube.h"
#include "youtube_proto.h"
#include "youtube_storage.h"
#include "youtube_screens.h"
#include "wifi_service.h"

#define MAX_CAPTURED_MSGS 8

typedef struct {
    int count;
    yt_chat_msg_t msgs[MAX_CAPTURED_MSGS];
} msg_capture_t;

static void capture_msg_cb(const yt_chat_msg_t *msg, void *user_data)
{
    msg_capture_t *cap = (msg_capture_t *)user_data;
    if (cap == NULL || msg == NULL) {
        return;
    }
    if (cap->count < MAX_CAPTURED_MSGS) {
        cap->msgs[cap->count++] = *msg;
    }
}

TEST_CASE("youtube_proto sanitiza handles, URLs e videoId com limites", "[app_youtube]")
{
    char out[YT_MAX_CHANNEL_LEN];
    char vid[YT_VIDEO_ID_LEN];

    TEST_ASSERT_FALSE(youtube_sanitize_channel(NULL, out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("", out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("   @   ", out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("bad handle!", out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("v:short", out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("v:4t4AQ15yj1M_extra", out, sizeof(out)));
    TEST_ASSERT_FALSE(youtube_sanitize_channel("abcdefghijklmnopqrstuvwxyz12345", out, sizeof(out)));

    TEST_ASSERT_TRUE(youtube_sanitize_channel("  @LofiGirl  ", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("@LofiGirl", out);
    TEST_ASSERT_FALSE(youtube_is_video_id(out, vid, sizeof(vid)));

    TEST_ASSERT_TRUE(youtube_sanitize_channel("NASA", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("@NASA", out);

    TEST_ASSERT_TRUE(youtube_sanitize_channel("https://www.youtube.com/@CazeTV/live", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("@CazeTV", out);

    TEST_ASSERT_TRUE(youtube_sanitize_channel("v:4t4AQ15yj1M", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("v:4t4AQ15yj1M", out);
    TEST_ASSERT_TRUE(youtube_is_video_id(out, vid, sizeof(vid)));
    TEST_ASSERT_EQUAL_STRING("4t4AQ15yj1M", vid);

    TEST_ASSERT_TRUE(youtube_sanitize_channel("https://youtu.be/4t4AQ15yj1M?si=abc", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("v:4t4AQ15yj1M", out);

    TEST_ASSERT_TRUE(youtube_sanitize_channel("https://www.youtube.com/watch?v=4t4AQ15yj1M&t=5", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("v:4t4AQ15yj1M", out);

    TEST_ASSERT_TRUE(youtube_channel_equals_ci("@LofiGirl", "@lofigirl"));
    TEST_ASSERT_FALSE(youtube_channel_equals_ci("v:4t4AQ15yj1M", "v:4t4aq15yj1m"));
}

TEST_CASE("youtube_proto resolve_url streaming parser 1-byte-at-a-time", "[app_youtube]")
{
    static const char *const k_online =
        "{\"responseContext\":{},\"endpoint\":{\"commandMetadata\":{},"
        "\"watchEndpoint\":{\"videoId\":\"4t4AQ15yj1M\",\"playerParams\":\"abc\"}}}";
    static const char *const k_offline =
        "{\"responseContext\":{},\"endpoint\":{\"browseEndpoint\":{\"browseId\":\"UCIwspRtKNszHhIhl36gREjQ\"}}}";
    static const char *const k_unknown = "{\"responseContext\":{}}";

    yt_resolve_parser_t rp;
    youtube_resolve_parser_init(&rp);
    for (size_t i = 0; k_online[i] != '\0'; i++) {
        youtube_resolve_parser_feed(&rp, &k_online[i], 1);
    }
    TEST_ASSERT_EQUAL_INT(YT_CHAN_ONLINE, youtube_resolve_parser_status(&rp));
    TEST_ASSERT_EQUAL_STRING("4t4AQ15yj1M", rp.video_id);

    youtube_resolve_parser_init(&rp);
    for (size_t i = 0; k_offline[i] != '\0'; i++) {
        youtube_resolve_parser_feed(&rp, &k_offline[i], 1);
    }
    TEST_ASSERT_EQUAL_INT(YT_CHAN_OFFLINE, youtube_resolve_parser_status(&rp));

    youtube_resolve_parser_init(&rp);
    youtube_resolve_parser_feed(&rp, k_unknown, strlen(k_unknown));
    TEST_ASSERT_EQUAL_INT(YT_CHAN_UNKNOWN, youtube_resolve_parser_status(&rp));
}

TEST_CASE("youtube_proto bootstrap parser extrai versao e prefere 2o reload token longo", "[app_youtube]")
{
    char tok1[560];
    char tok2[560];
    memset(tok1, 'A', 540); tok1[540] = '\0';
    memset(tok2, 'B', 542); tok2[542] = '\0';

    char html[1800];
    int n = snprintf(html, sizeof(html),
                     "<script>ytcfg.set({\"INNERTUBE_CLIENT_VERSION\":\"2.20261225.01.00\"});</script>"
                     "{\"invalidationContinuationData\":{\"invalidationId\":{\"x\":1},\"continuation\":\"INV_FALLBACK\"}}"
                     "{\"reloadContinuationData\":{\"continuation\":\"%s\"}}"
                     "{\"reloadContinuationData\":{\"continuation\":\"%s\"}}",
                     tok1, tok2);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(html));

    yt_bootstrap_parser_t bp;
    youtube_bootstrap_parser_init(&bp);
    for (size_t off = 0; off < (size_t)n; off += 17) {
        size_t chunk = ((size_t)n - off < 17) ? ((size_t)n - off) : 17;
        youtube_bootstrap_parser_feed(&bp, html + off, chunk);
    }

    TEST_ASSERT_EQUAL_STRING("2.20261225.01.00", youtube_bootstrap_get_client_ver(&bp));
    TEST_ASSERT_EQUAL_UINT8(2, bp.reload_count);
    TEST_ASSERT_EQUAL_STRING(tok2, youtube_bootstrap_get_continuation(&bp));

    /* Fallback para invalidationContinuationData quando nao ha reload */
    static const char *const k_only_inv =
        "{\"invalidationContinuationData\":{\"invalidationId\":{\"objectId\":\"abc\"},\"continuation\":\"INV_ONLY_TOK\"}}";
    youtube_bootstrap_parser_init(&bp);
    youtube_bootstrap_parser_feed(&bp, k_only_inv, strlen(k_only_inv));
    TEST_ASSERT_EQUAL_STRING("INV_ONLY_TOK", youtube_bootstrap_get_continuation(&bp));
    TEST_ASSERT_EQUAL_STRING(YT_DEFAULT_CLIENT_VER, youtube_bootstrap_get_client_ver(&bp));

    /* Ignora tokens curtos de menu (ex.: 44 chars em /youtubei/v1/next) apos token longo (>= 100 chars) */
    char short_tok[50];
    memset(short_tok, 's', 44); short_tok[44] = '\0';
    int n2 = snprintf(html, sizeof(html),
                      "{\"reloadContinuationData\":{\"continuation\":\"%s\"}}"
                      "{\"reloadContinuationData\":{\"continuation\":\"%s\"}}",
                      tok1, short_tok);
    TEST_ASSERT_TRUE(n2 > 0 && n2 < (int)sizeof(html));
    youtube_bootstrap_parser_init(&bp);
    youtube_bootstrap_parser_feed(&bp, html, (size_t)n2);
    TEST_ASSERT_EQUAL_UINT8(1, bp.reload_count);
    TEST_ASSERT_EQUAL_STRING(tok1, youtube_bootstrap_get_continuation(&bp));
}

TEST_CASE("youtube_proto chat parser ignora responseContext, decodifica UTF-8/emoji/badges/SuperChat e fragmentacao", "[app_youtube]")
{
    char next_tok[520];
    memset(next_tok, 'Z', 505); next_tok[505] = '\0';

    char json[2600];
    int n = snprintf(json, sizeof(json),
        "{\n"
        "  \"responseContext\": {\n"
        "    \"renderers\": [\"liveChatTextMessageRenderer\", \"liveChatPaidMessageRenderer\"]\n"
        "  },\n"
        "  \"continuationContents\": {\n"
        "    \"liveChatContinuation\": {\n"
        "      \"continuations\": [\n"
        "        {\"invalidationContinuationData\": {\"timeoutMs\": 10000, \"continuation\": \"%s\"}}\n"
        "      ],\n"
        "      \"actions\": [\n"
        "        {\"addChatItemAction\": {\"item\": {\"liveChatTextMessageRenderer\": {\n"
        "          \"message\": {\"runs\": [\n"
        "            {\"text\": \"A\\u00e7\\u00e3o #1 \"},\n"
        "            {\"emoji\": {\"shortcuts\": [\":fire:\"], \"emojiId\": \"\\ud83d\\udd25\"}}\n"
        "          ]},\n"
        "          \"authorName\": {\"simpleText\": \"@JoaoMod\"},\n"
        "          \"id\": \"id_1\",\n"
        "          \"authorBadges\": [{\"liveChatAuthorBadgeRenderer\": {\"icon\": {\"iconType\": \"MODERATOR\"}}}]\n"
        "        }}}},\n"
        "        {\"addChatItemAction\": {\"item\": {\"liveChatPaidMessageRenderer\": {\n"
        "          \"id\": \"id_2\",\n"
        "          \"authorName\": {\"simpleText\": \"@Maria\"},\n"
        "          \"purchaseAmountText\": {\"simpleText\": \"R$ 20,00\"},\n"
        "          \"message\": {\"runs\": [{\"text\": \"Bom #show!\"}]}\n"
        "        }}}},\n"
        "        {\"addChatItemAction\": {\"item\": {\"liveChatTextMessageRenderer\": {\n"
        "          \"id\": \"id_3\",\n"
        "          \"authorName\": {\"simpleText\": \"@Dono\"},\n"
        "          \"authorBadges\": [{\"liveChatAuthorBadgeRenderer\": {\"icon\": {\"iconType\": \"OWNER\"}}}],\n"
        "          \"message\": {\"runs\": [{\"text\": \"Bem-vindos!\"}]}\n"
        "        }}}}\n"
        "      ]\n"
        "    }\n"
        "  }\n"
        "}", next_tok);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(json));

    /* Feed 1 byte at a time */
    msg_capture_t cap1;
    memset(&cap1, 0, sizeof(cap1));
    yt_chat_parser_t p1;
    youtube_chat_parser_init(&p1, capture_msg_cb, &cap1);
    for (int i = 0; i < n; i++) {
        youtube_chat_parser_feed(&p1, &json[i], 1);
    }

    TEST_ASSERT_TRUE(p1.has_next_cont);
    TEST_ASSERT_EQUAL_STRING(next_tok, p1.next_cont);
    TEST_ASSERT_EQUAL_UINT32(10000U, p1.timeout_ms);
    TEST_ASSERT_EQUAL_UINT32(YT_POLL_MAX_MS, youtube_clamp_poll_ms(p1.timeout_ms));
    TEST_ASSERT_EQUAL_UINT32(YT_POLL_MIN_MS, youtube_clamp_poll_ms(500U));
    TEST_ASSERT_EQUAL_UINT32(YT_POLL_DEFAULT_MS, youtube_clamp_poll_ms(0U));
    TEST_ASSERT_EQUAL_INT(3, cap1.count);

    TEST_ASSERT_EQUAL_STRING("@JoaoMod", cap1.msgs[0].user);
    TEST_ASSERT_EQUAL_STRING("5E84F1", cap1.msgs[0].color_hex);
    TEST_ASSERT_EQUAL_STRING("Ação  1 :fire:", cap1.msgs[0].text);

    TEST_ASSERT_EQUAL_STRING("@Maria", cap1.msgs[1].user);
    TEST_ASSERT_EQUAL_STRING("FFB300", cap1.msgs[1].color_hex);
    TEST_ASSERT_EQUAL_STRING("[R$ 20,00] Bom  show!", cap1.msgs[1].text);

    TEST_ASSERT_EQUAL_STRING("@Dono", cap1.msgs[2].user);
    TEST_ASSERT_EQUAL_STRING("FFD600", cap1.msgs[2].color_hex);
    TEST_ASSERT_EQUAL_STRING("Bem-vindos!", cap1.msgs[2].text);

    /* Feed in 7-byte chunks -> must produce identical output */
    msg_capture_t cap7;
    memset(&cap7, 0, sizeof(cap7));
    yt_chat_parser_t p7;
    youtube_chat_parser_init(&p7, capture_msg_cb, &cap7);
    for (int off = 0; off < n; off += 7) {
        size_t chunk = (n - off < 7) ? (size_t)(n - off) : 7;
        youtube_chat_parser_feed(&p7, json + off, chunk);
    }
    TEST_ASSERT_EQUAL_INT(cap1.count, cap7.count);
    TEST_ASSERT_EQUAL_STRING(p1.next_cont, p7.next_cont);
    for (int i = 0; i < cap1.count; i++) {
        TEST_ASSERT_EQUAL_STRING(cap1.msgs[i].user, cap7.msgs[i].user);
        TEST_ASSERT_EQUAL_STRING(cap1.msgs[i].color_hex, cap7.msgs[i].color_hex);
        TEST_ASSERT_EQUAL_STRING(cap1.msgs[i].text, cap7.msgs[i].text);
    }

    char fmt[256];
    TEST_ASSERT_TRUE(youtube_format_recolor_line(&cap1.msgs[0], fmt, sizeof(fmt)) > 0);
    TEST_ASSERT_EQUAL_STRING("#5E84F1 @JoaoMod#: Ação  1 :fire:", fmt);
}

TEST_CASE("youtube_storage defaults, duplicados CI, limite de 8 e fonte", "[app_youtube]")
{
    youtube_storage_reset_for_test();
    yt_channel_list_t list;
    TEST_ASSERT_FALSE(youtube_storage_load(&list));
    TEST_ASSERT_EQUAL_UINT8(3, list.count);
    TEST_ASSERT_EQUAL_STRING("@LofiGirl", list.names[0]);
    TEST_ASSERT_EQUAL_STRING("@CazeTV", list.names[1]);
    TEST_ASSERT_EQUAL_STRING("@NASA", list.names[2]);

    /* Duplicado case-insensitive rejeitado */
    TEST_ASSERT_FALSE(youtube_storage_add_channel(&list, "@lofigirl"));

    /* Preenche ate o limite */
    const char *extras[5] = {"@c4", "@c5", "@c6", "@c7", "@c8"};
    for (int i = 0; i < 5; i++) {
        TEST_ASSERT_TRUE(youtube_storage_add_channel(&list, extras[i]));
    }
    TEST_ASSERT_EQUAL_UINT8(YT_MAX_CHANNELS, list.count);
    TEST_ASSERT_FALSE(youtube_storage_add_channel(&list, "@c9"));

    TEST_ASSERT_TRUE(youtube_storage_save(&list));
    yt_channel_list_t loaded;
    TEST_ASSERT_TRUE(youtube_storage_load(&loaded));
    TEST_ASSERT_EQUAL_UINT8(YT_MAX_CHANNELS, loaded.count);
    TEST_ASSERT_TRUE(youtube_storage_remove_channel(&loaded, "cazetv"));
    TEST_ASSERT_EQUAL_UINT8(YT_MAX_CHANNELS - 1, loaded.count);

    TEST_ASSERT_EQUAL_INT(YT_FONT_MEDIUM, youtube_storage_load_font_size());
    TEST_ASSERT_EQUAL_INT(YT_FONT_MEDIUM, youtube_storage_sanitize_font_size(-1));
    TEST_ASSERT_EQUAL_INT(YT_FONT_MEDIUM, youtube_storage_sanitize_font_size(99));
    TEST_ASSERT_TRUE(youtube_storage_save_font_size(YT_FONT_LARGE));
    TEST_ASSERT_EQUAL_INT(YT_FONT_LARGE, youtube_storage_load_font_size());
    TEST_ASSERT_TRUE(youtube_storage_save_font_size(YT_FONT_SMALL));
    TEST_ASSERT_EQUAL_INT(YT_FONT_SMALL, youtube_storage_load_font_size());
    youtube_storage_reset_for_test();
}

TEST_CASE("app_youtube ciclo de vida adquire e libera Wi-Fi e keep_screen_on", "[app_youtube]")
{
    wifi_service_reset_for_test();
    youtube_storage_reset_for_test();

    const app_desc_t *desc = app_youtube_get_desc();
    TEST_ASSERT_NOT_NULL(desc);
    TEST_ASSERT_EQUAL_STRING("app_youtube", desc->id);
    TEST_ASSERT_EQUAL_UINT8(2, desc->page_count);
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());

    TEST_ASSERT_TRUE(desc->on_start(NULL));
    TEST_ASSERT_TRUE(app_youtube_is_running());
    TEST_ASSERT_EQUAL_INT(1, wifi_service_get_refcount());
    TEST_ASSERT_FALSE(desc->wants_keep_screen_on());

    desc->on_stop();
    TEST_ASSERT_FALSE(app_youtube_is_running());
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());

    youtube_storage_reset_for_test();
    wifi_service_reset_for_test();
}
