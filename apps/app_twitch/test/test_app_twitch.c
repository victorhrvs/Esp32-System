#include <string.h>
#include "unity.h"
#include "app_twitch.h"
#include "twitch_irc.h"
#include "twitch_storage.h"
#include "wifi_service.h"

TEST_CASE("twitch_irc sanitiza canal e gera sequencia de login obrigatoria", "[app_twitch]")
{
    char chan[TWITCH_MAX_CHANNEL_LEN];
    TEST_ASSERT_FALSE(twitch_sanitize_channel(NULL, chan, sizeof(chan)));
    TEST_ASSERT_FALSE(twitch_sanitize_channel("   ###  ", chan, sizeof(chan)));
    TEST_ASSERT_FALSE(twitch_sanitize_channel("bad-name!", chan, sizeof(chan)));
    TEST_ASSERT_TRUE(twitch_sanitize_channel("  #GauLes_BR ", chan, sizeof(chan)));
    TEST_ASSERT_EQUAL_STRING("gaules_br", chan);

    char login[256];
    int n = twitch_build_login_sequence("#Alanzoka", 42, login, sizeof(login));
    TEST_ASSERT_TRUE(n > 0);

    const char *p_cap = strstr(login, "CAP REQ :twitch.tv/tags\r\n");
    const char *p_pass = strstr(login, "PASS oauth:12345\r\n");
    const char *p_nick = strstr(login, "NICK justinfan");
    const char *p_join = strstr(login, "JOIN #alanzoka\r\n");
    TEST_ASSERT_NOT_NULL(p_cap);
    TEST_ASSERT_NOT_NULL(p_pass);
    TEST_ASSERT_NOT_NULL(p_nick);
    TEST_ASSERT_NOT_NULL(p_join);
    TEST_ASSERT_TRUE(p_cap < p_pass && p_pass < p_nick && p_nick < p_join);
}

TEST_CASE("twitch_irc parseia PING/PONG, tags color/display-name e sanitiza recolor", "[app_twitch]")
{
    twitch_irc_event_t ev;

    TEST_ASSERT_TRUE(twitch_parse_line("PING :tmi.twitch.tv", &ev));
    TEST_ASSERT_EQUAL_INT(TWITCH_IRC_EV_PING, ev.type);
    TEST_ASSERT_EQUAL_STRING("PONG :tmi.twitch.tv\r\n", ev.pong_line);

    TEST_ASSERT_TRUE(twitch_parse_line(
        "@badge-info=;color=#9146FF;display-name=Joao\\sDev;mod=0 :joaodev!joaodev@tmi.twitch.tv PRIVMSG #gaules :Ola #mundo!",
        &ev));
    TEST_ASSERT_EQUAL_INT(TWITCH_IRC_EV_CHAT, ev.type);
    TEST_ASSERT_EQUAL_STRING("9146FF", ev.chat.color_hex);
    TEST_ASSERT_EQUAL_STRING("Joao Dev", ev.chat.user);
    TEST_ASSERT_EQUAL_STRING("Ola  mundo!", ev.chat.text);

    char fmt[256];
    TEST_ASSERT_TRUE(twitch_format_recolor_line(&ev.chat, fmt, sizeof(fmt)) > 0);
    TEST_ASSERT_EQUAL_STRING("#9146FF Joao Dev#: Ola  mundo!", fmt);

    /* color= vazia -> fallback #EFEFF1 e display-name vazio -> prefix nick */
    TEST_ASSERT_TRUE(twitch_parse_line(
        "@color=;display-name= :visitante42!u@tmi.twitch.tv PRIVMSG #gaules :Oi",
        &ev));
    TEST_ASSERT_EQUAL_STRING("EFEFF1", ev.chat.color_hex);
    TEST_ASSERT_EQUAL_STRING("visitante42", ev.chat.user);
    TEST_ASSERT_EQUAL_STRING("Oi", ev.chat.text);

    TEST_ASSERT_TRUE(twitch_parse_line(":tmi.twitch.tv 366 justinfan123 #gaules :End of /NAMES list", &ev));
    TEST_ASSERT_EQUAL_INT(TWITCH_IRC_EV_JOINED, ev.type);

    TEST_ASSERT_FALSE(twitch_parse_line(NULL, &ev));
    TEST_ASSERT_FALSE(twitch_parse_line("", &ev));
}

TEST_CASE("twitch_irc parseia uptime decapi", "[app_twitch]")
{
    TEST_ASSERT_EQUAL_INT(TWITCH_CHAN_UNKNOWN, twitch_parse_decapi_uptime(NULL));
    TEST_ASSERT_EQUAL_INT(TWITCH_CHAN_UNKNOWN, twitch_parse_decapi_uptime("  "));
    TEST_ASSERT_EQUAL_INT(TWITCH_CHAN_OFFLINE, twitch_parse_decapi_uptime("gaules is offline"));
    TEST_ASSERT_EQUAL_INT(TWITCH_CHAN_OFFLINE, twitch_parse_decapi_uptime("User not found"));
    TEST_ASSERT_EQUAL_INT(TWITCH_CHAN_ONLINE, twitch_parse_decapi_uptime("3 hours, 15 minutes"));
}

TEST_CASE("twitch_storage defaults, limite de 8 canais e remocao", "[app_twitch]")
{
    twitch_storage_reset_for_test();
    twitch_channel_list_t list;
    TEST_ASSERT_FALSE(twitch_storage_load(&list));
    TEST_ASSERT_EQUAL_UINT8(3, list.count);
    TEST_ASSERT_EQUAL_STRING("gaules", list.names[0]);

    /* Duplicado rejeitado */
    TEST_ASSERT_FALSE(twitch_storage_add_channel(&list, "#GAULES"));

    /* Preenche ate o limite */
    const char *extras[5] = {"c4", "c5", "c6", "c7", "c8"};
    for (int i = 0; i < 5; i++) {
        TEST_ASSERT_TRUE(twitch_storage_add_channel(&list, extras[i]));
    }
    TEST_ASSERT_EQUAL_UINT8(TWITCH_MAX_CHANNELS, list.count);
    /* N+1 rejeitado */
    TEST_ASSERT_FALSE(twitch_storage_add_channel(&list, "c9"));

    TEST_ASSERT_TRUE(twitch_storage_save(&list));
    twitch_channel_list_t loaded;
    TEST_ASSERT_TRUE(twitch_storage_load(&loaded));
    TEST_ASSERT_EQUAL_UINT8(TWITCH_MAX_CHANNELS, loaded.count);
    TEST_ASSERT_TRUE(twitch_storage_remove_channel(&loaded, "alanzoka"));
    TEST_ASSERT_EQUAL_UINT8(TWITCH_MAX_CHANNELS - 1, loaded.count);
    twitch_storage_reset_for_test();
}

TEST_CASE("twitch_storage persiste e faz clamp de tamanho de fonte e preserva UTF-8", "[app_twitch]")
{
    twitch_storage_reset_for_test();
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_MEDIUM, twitch_storage_load_font_size());
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_SMALL, twitch_storage_sanitize_font_size(TWITCH_FONT_SMALL));
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_LARGE, twitch_storage_sanitize_font_size(TWITCH_FONT_LARGE));
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_MEDIUM, twitch_storage_sanitize_font_size(99));
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_MEDIUM, twitch_storage_sanitize_font_size(-1));

    TEST_ASSERT_TRUE(twitch_storage_save_font_size(TWITCH_FONT_LARGE));
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_LARGE, twitch_storage_load_font_size());
    TEST_ASSERT_TRUE(twitch_storage_save_font_size(TWITCH_FONT_SMALL));
    TEST_ASSERT_EQUAL_INT(TWITCH_FONT_SMALL, twitch_storage_load_font_size());
    twitch_storage_reset_for_test();

    twitch_irc_event_t ev;
    TEST_ASSERT_TRUE(twitch_parse_line(
        "@color=#00E676;display-name=Ação :acao!u@tmi.twitch.tv PRIVMSG #gaules :Ação: já está funcionando, é ótimo! çÇ",
        &ev));
    TEST_ASSERT_EQUAL_STRING("Ação", ev.chat.user);
    TEST_ASSERT_EQUAL_STRING("Ação: já está funcionando, é ótimo! çÇ", ev.chat.text);
}

TEST_CASE("app_twitch ciclo de vida adquire e libera Wi-Fi", "[app_twitch]")
{
    wifi_service_reset_for_test();
    twitch_storage_reset_for_test();

    const app_desc_t *desc = app_twitch_get_desc();
    TEST_ASSERT_NOT_NULL(desc);
    TEST_ASSERT_EQUAL_STRING("app_twitch", desc->id);
    TEST_ASSERT_EQUAL_UINT8(2, desc->page_count);
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());

    TEST_ASSERT_TRUE(desc->on_start(NULL));
    TEST_ASSERT_TRUE(app_twitch_is_running());
    TEST_ASSERT_EQUAL_INT(1, wifi_service_get_refcount());

    desc->on_stop();
    TEST_ASSERT_FALSE(app_twitch_is_running());
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());

    twitch_storage_reset_for_test();
    wifi_service_reset_for_test();
}
