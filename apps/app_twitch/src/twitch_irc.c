#include "twitch_irc.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool is_hex_digit_char(char c)
{
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

static bool contains_ci(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL || needle[0] == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static void copy_tag_unescaped(const char *src, size_t len, char *dst, size_t dst_sz)
{
    if (dst == NULL || dst_sz == 0) {
        return;
    }
    size_t di = 0;
    for (size_t i = 0; i < len && di + 1 < dst_sz; i++) {
        char c = src[i];
        if (c == '\\' && i + 1 < len) {
            char next = src[++i];
            if (next == 's') c = ' ';
            else if (next == ':') c = ';';
            else if (next == '\\') c = '\\';
            else if (next == 'r' || next == 'n') c = ' ';
            else c = next;
        }
        if ((unsigned char)c < 0x20U || c == '#') {
            c = ' ';
        }
        dst[di++] = c;
    }
    dst[di] = '\0';
}

bool twitch_sanitize_channel(const char *in, char *out, size_t out_sz)
{
    if (in == NULL || out == NULL || out_sz < 2) {
        return false;
    }
    const char *p = in;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == '#') {
        p++;
    }
    size_t len = 0;
    while (*p != '\0') {
        unsigned char uc = (unsigned char)*p;
        if (uc == ' ' || uc == '\t' || uc == '\r' || uc == '\n') {
            break;
        }
        if ((uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') ||
            (uc >= '0' && uc <= '9') || uc == '_') {
            if (len + 1 >= out_sz || len >= (TWITCH_MAX_CHANNEL_LEN - 1)) {
                return false;
            }
            out[len++] = (char)tolower(uc);
            p++;
        } else {
            return false;
        }
    }
    if (len == 0) {
        out[0] = '\0';
        return false;
    }
    out[len] = '\0';
    return true;
}

int twitch_build_login_sequence(const char *channel, uint32_t rand_seed, char *out, size_t out_sz)
{
    if (channel == NULL || out == NULL || out_sz < 64) {
        return -1;
    }
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (!twitch_sanitize_channel(channel, clean, sizeof(clean))) {
        return -1;
    }
    uint32_t nick_num = 10000U + (rand_seed % 90000U);
    int n = snprintf(out, out_sz,
                     "CAP REQ :twitch.tv/tags\r\n"
                     "PASS oauth:12345\r\n"
                     "NICK justinfan%u\r\n"
                     "JOIN #%s\r\n",
                     (unsigned)nick_num,
                     clean);
    if (n <= 0 || (size_t)n >= out_sz) {
        return -1;
    }
    return n;
}

static void parse_tags(const char *tags_start, const char *tags_end,
                       char *color_out, size_t color_sz,
                       char *name_out, size_t name_sz)
{
    if (color_sz >= 7) {
        memcpy(color_out, TWITCH_DEFAULT_COLOR_HEX, 7);
    }
    if (name_sz > 0) {
        name_out[0] = '\0';
    }

    const char *p = tags_start;
    while (p < tags_end) {
        const char *semi = (const char *)memchr(p, ';', (size_t)(tags_end - p));
        const char *end = (semi != NULL) ? semi : tags_end;
        size_t kv_len = (size_t)(end - p);

        if (kv_len >= 6 && strncmp(p, "color=", 6) == 0) {
            const char *val = p + 6;
            size_t vlen = kv_len - 6;
            if (vlen == 7 && val[0] == '#') {
                bool valid = true;
                for (size_t i = 1; i < 7; i++) {
                    if (!is_hex_digit_char(val[i])) {
                        valid = false;
                        break;
                    }
                }
                if (valid && color_sz >= 7) {
                    for (size_t i = 0; i < 6; i++) {
                        color_out[i] = (char)toupper((unsigned char)val[i + 1]);
                    }
                    color_out[6] = '\0';
                }
            }
        } else if (kv_len >= 13 && strncmp(p, "display-name=", 13) == 0) {
            const char *val = p + 13;
            size_t vlen = kv_len - 13;
            if (vlen > 0) {
                copy_tag_unescaped(val, vlen, name_out, name_sz);
            }
        }

        if (semi == NULL) {
            break;
        }
        p = semi + 1;
    }
}

bool twitch_parse_line(const char *line, twitch_irc_event_t *out)
{
    if (line == NULL || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    while (*line == '\r' || *line == '\n') {
        line++;
    }
    if (*line == '\0') {
        return false;
    }

    /* PING :tmi.twitch.tv */
    if (strncmp(line, "PING", 4) == 0 && (line[4] == ' ' || line[4] == '\0')) {
        const char *arg = (line[4] == ' ') ? (line + 5) : ":tmi.twitch.tv";
        while (*arg == ' ') arg++;
        char clean_arg[72];
        size_t i = 0;
        while (arg[i] != '\0' && arg[i] != '\r' && arg[i] != '\n' && i + 1 < sizeof(clean_arg)) {
            clean_arg[i] = arg[i];
            i++;
        }
        clean_arg[i] = '\0';
        if (clean_arg[0] == '\0') {
            snprintf(clean_arg, sizeof(clean_arg), ":tmi.twitch.tv");
        }
        out->type = TWITCH_IRC_EV_PING;
        snprintf(out->pong_line, sizeof(out->pong_line), "PONG %s\r\n", clean_arg);
        return true;
    }

    const char *p = line;
    char color_hex[7] = TWITCH_DEFAULT_COLOR_HEX;
    char disp_name[TWITCH_MAX_USER_LEN] = {0};

    if (*p == '@') {
        const char *sp = strchr(p, ' ');
        if (sp == NULL) {
            return false;
        }
        parse_tags(p + 1, sp, color_hex, sizeof(color_hex), disp_name, sizeof(disp_name));
        p = sp + 1;
        while (*p == ' ') p++;
    }

    char prefix_nick[TWITCH_MAX_USER_LEN] = {0};
    if (*p == ':') {
        p++;
        const char *sp = strchr(p, ' ');
        if (sp == NULL) {
            return false;
        }
        const char *bang = (const char *)memchr(p, '!', (size_t)(sp - p));
        const char *nick_end = (bang != NULL) ? bang : sp;
        size_t nlen = (size_t)(nick_end - p);
        if (nlen >= sizeof(prefix_nick)) {
            nlen = sizeof(prefix_nick) - 1;
        }
        for (size_t i = 0; i < nlen; i++) {
            char c = p[i];
            if (c == '#' || (unsigned char)c < 0x20U) c = '_';
            prefix_nick[i] = c;
        }
        prefix_nick[nlen] = '\0';
        p = sp + 1;
        while (*p == ' ') p++;
    }

    if (strncmp(p, "PRIVMSG ", 8) == 0) {
        const char *msg = strstr(p + 8, " :");
        if (msg == NULL) {
            return false;
        }
        msg += 2;

        out->type = TWITCH_IRC_EV_CHAT;
        memcpy(out->chat.color_hex, color_hex, 7);
        if (disp_name[0] != '\0') {
            snprintf(out->chat.user, sizeof(out->chat.user), "%s", disp_name);
        } else if (prefix_nick[0] != '\0') {
            snprintf(out->chat.user, sizeof(out->chat.user), "%s", prefix_nick);
        } else {
            snprintf(out->chat.user, sizeof(out->chat.user), "anon");
        }

        size_t ti = 0;
        for (const char *mp = msg; *mp != '\0' && *mp != '\r' && *mp != '\n' &&
                                   ti + 1 < sizeof(out->chat.text); mp++) {
            unsigned char c = (unsigned char)*mp;
            if (c == '#' || c < 0x20U) {
                out->chat.text[ti++] = ' ';
            } else {
                out->chat.text[ti++] = (char)c;
            }
        }
        out->chat.text[ti] = '\0';
        return true;
    }

    if (strncmp(p, "JOIN ", 5) == 0 ||
        strncmp(p, "001 ", 4) == 0 ||
        strncmp(p, "366 ", 4) == 0) {
        out->type = TWITCH_IRC_EV_JOINED;
        return true;
    }

    return false;
}

int twitch_format_recolor_line(const twitch_chat_msg_t *msg, char *out, size_t out_sz)
{
    if (msg == NULL || out == NULL || out_sz < 16) {
        return -1;
    }
    const char *hex = (msg->color_hex[0] != '\0') ? msg->color_hex : TWITCH_DEFAULT_COLOR_HEX;
    int n = snprintf(out, out_sz, "#%s %s#: %s", hex, msg->user, msg->text);
    if (n < 0) {
        out[0] = '\0';
        return -1;
    }
    if ((size_t)n >= out_sz) {
        return (int)(out_sz - 1);
    }
    return n;
}

twitch_chan_status_t twitch_parse_decapi_uptime(const char *body)
{
    if (body == NULL) {
        return TWITCH_CHAN_UNKNOWN;
    }
    while (*body == ' ' || *body == '\t' || *body == '\r' || *body == '\n') {
        body++;
    }
    if (*body == '\0') {
        return TWITCH_CHAN_UNKNOWN;
    }
    if (contains_ci(body, "offline") ||
        contains_ci(body, "not found") ||
        contains_ci(body, "error") ||
        contains_ci(body, "no user") ||
        contains_ci(body, "suspended")) {
        return TWITCH_CHAN_OFFLINE;
    }
    if (contains_ci(body, "second") ||
        contains_ci(body, "minute") ||
        contains_ci(body, "hour") ||
        contains_ci(body, "day") ||
        contains_ci(body, "week")) {
        return TWITCH_CHAN_ONLINE;
    }
    for (const char *p = body; *p != '\0'; p++) {
        if (isdigit((unsigned char)*p)) {
            return TWITCH_CHAN_ONLINE;
        }
    }
    return TWITCH_CHAN_UNKNOWN;
}
