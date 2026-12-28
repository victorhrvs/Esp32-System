#ifndef TWITCH_IRC_H
#define TWITCH_IRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TWITCH_IRC_HOST          "irc.chat.twitch.tv"
#define TWITCH_IRC_PORT_STR      "6667"
#define TWITCH_MAX_CHANNEL_LEN   26
#define TWITCH_MAX_USER_LEN      32
#define TWITCH_MAX_MSG_LEN       160
#define TWITCH_MAX_FEED_MSGS     24
#define TWITCH_DEFAULT_COLOR_HEX "EFEFF1"

typedef enum {
    TWITCH_CHAN_UNKNOWN = 0,
    TWITCH_CHAN_OFFLINE,
    TWITCH_CHAN_ONLINE
} twitch_chan_status_t;

typedef enum {
    TWITCH_IRC_EV_NONE = 0,
    TWITCH_IRC_EV_PING,
    TWITCH_IRC_EV_JOINED,
    TWITCH_IRC_EV_CHAT
} twitch_irc_event_type_t;

typedef struct {
    char user[TWITCH_MAX_USER_LEN];
    char color_hex[7];
    char text[TWITCH_MAX_MSG_LEN];
} twitch_chat_msg_t;

typedef struct {
    twitch_irc_event_type_t type;
    char pong_line[96];
    twitch_chat_msg_t chat;
} twitch_irc_event_t;

bool twitch_sanitize_channel(const char *in, char *out, size_t out_sz);
int twitch_build_login_sequence(const char *channel, uint32_t rand_seed, char *out, size_t out_sz);
bool twitch_parse_line(const char *line, twitch_irc_event_t *out);
int twitch_format_recolor_line(const twitch_chat_msg_t *msg, char *out, size_t out_sz);
twitch_chan_status_t twitch_parse_decapi_uptime(const char *body);

#ifdef __cplusplus
}
#endif

#endif /* TWITCH_IRC_H */
