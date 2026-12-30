#include "youtube_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_vid_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

static bool is_handle_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '.' || c == '-';
}

static bool is_valid_vid11(const char *s)
{
    if (s == NULL) {
        return false;
    }
    for (size_t i = 0; i < 11; i++) {
        if (!is_vid_char((unsigned char)s[i])) {
            return false;
        }
    }
    return true;
}

static uint32_t fnv1a_init(void)
{
    return 2166136261U;
}

static uint32_t fnv1a_update(uint32_t h, const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        h ^= (uint32_t)(unsigned char)s[i];
        h *= 16777619U;
    }
    return h;
}

static bool str_equals_ci(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void append_sanitized_char(char *dst, size_t dst_sz, char c)
{
    if (dst == NULL || dst_sz < 2) {
        return;
    }
    size_t len = strlen(dst);
    if (len + 1 >= dst_sz) {
        return;
    }
    unsigned char uc = (unsigned char)c;
    if (uc == '#' || uc < 0x20U) {
        c = ' ';
    }
    dst[len] = c;
    dst[len + 1] = '\0';
}

static void append_sanitized_str(char *dst, size_t dst_sz, const char *src, size_t src_len)
{
    if (dst == NULL || src == NULL || dst_sz < 2) {
        return;
    }
    size_t len = strlen(dst);
    for (size_t i = 0; i < src_len && len + 1 < dst_sz; i++) {
        unsigned char uc = (unsigned char)src[i];
        dst[len++] = (uc == '#' || uc < 0x20U) ? ' ' : (char)uc;
    }
    dst[len] = '\0';
}

static void copy_sanitized_str(char *dst, size_t dst_sz, const char *src, size_t src_len)
{
    if (dst == NULL || dst_sz == 0) {
        return;
    }
    dst[0] = '\0';
    append_sanitized_str(dst, dst_sz, src, src_len);
}

static void append_utf8_bmp(char *dst, size_t dst_sz, size_t *len_io, bool *trunc_io,
                            uint16_t cp, bool sanitize_recolor)
{
    /* Skip UTF-16 surrogate halves so emoji sequences don't emit invalid UTF-8 */
    if (cp >= 0xD800U && cp <= 0xDFFFU) {
        return;
    }
    char u[4];
    size_t n = 0;
    if (cp < 0x80U) {
        char c = (char)cp;
        if (sanitize_recolor && ((unsigned char)c < 0x20U || c == '#')) {
            c = ' ';
        }
        u[0] = c;
        n = 1;
    } else if (cp < 0x800U) {
        u[0] = (char)(0xC0U | (cp >> 6));
        u[1] = (char)(0x80U | (cp & 0x3FU));
        n = 2;
    } else {
        u[0] = (char)(0xE0U | (cp >> 12));
        u[1] = (char)(0x80U | ((cp >> 6) & 0x3FU));
        u[2] = (char)(0x80U | (cp & 0x3FU));
        n = 3;
    }

    if (*len_io + n >= dst_sz) {
        if (trunc_io != NULL) {
            *trunc_io = true;
        }
        return;
    }
    memcpy(dst + *len_io, u, n);
    *len_io += n;
    dst[*len_io] = '\0';
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

bool youtube_sanitize_channel(const char *in, char *out, size_t out_sz)
{
    if (in == NULL || out == NULL || out_sz < 4) {
        return false;
    }
    out[0] = '\0';

    const char *p = in;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p == '\0') {
        return false;
    }

    /* Check if input is a full YouTube URL containing youtu.be/<id>, watch?v=<id>, or /@handle */
    const char *yb = strstr(p, "youtu.be/");
    if (yb != NULL) {
        const char *id = yb + 9;
        if (is_valid_vid11(id) &&
            (id[11] == '\0' || id[11] == '?' || id[11] == '&' || id[11] == '/' ||
             id[11] == ' ' || id[11] == '\t' || id[11] == '\r' || id[11] == '\n')) {
            if (out_sz < 14) {
                return false;
            }
            out[0] = 'v';
            out[1] = ':';
            memcpy(out + 2, id, 11);
            out[13] = '\0';
            return true;
        }
        return false;
    }

    const char *vparam = strstr(p, "watch?");
    if (vparam != NULL) {
        const char *vq = strstr(vparam, "v=");
        if (vq == NULL) {
            return false;
        }
        const char *id = vq + 2;
        if (is_valid_vid11(id) &&
            (id[11] == '\0' || id[11] == '&' || id[11] == '#' ||
             id[11] == ' ' || id[11] == '\t' || id[11] == '\r' || id[11] == '\n')) {
            if (out_sz < 14) {
                return false;
            }
            out[0] = 'v';
            out[1] = ':';
            memcpy(out + 2, id, 11);
            out[13] = '\0';
            return true;
        }
        return false;
    }

    const char *yt_at = strstr(p, "youtube.com/@");
    if (yt_at != NULL) {
        p = yt_at + 12; /* points at '@' */
    }

    /* Check explicit video ID prefix "v:<11 chars>" */
    if ((p[0] == 'v' || p[0] == 'V') && p[1] == ':') {
        const char *id = p + 2;
        if (!is_valid_vid11(id)) {
            return false;
        }
        const char *tail = id + 11;
        while (*tail == ' ' || *tail == '\t' || *tail == '\r' || *tail == '\n') {
            tail++;
        }
        if (*tail != '\0' || out_sz < 14) {
            return false;
        }
        out[0] = 'v';
        out[1] = ':';
        memcpy(out + 2, id, 11);
        out[13] = '\0';
        return true;
    }

    /* Otherwise treat as @handle (strip optional leading '@') */
    if (*p == '@') {
        p++;
    }

    size_t max_handle = 30;
    if (out_sz < 3) {
        return false;
    }
    if (max_handle > out_sz - 2) {
        max_handle = out_sz - 2;
    }
    if (max_handle > (YT_MAX_CHANNEL_LEN - 2)) {
        max_handle = YT_MAX_CHANNEL_LEN - 2;
    }

    out[0] = '@';
    size_t len = 0;
    while (*p != '\0') {
        unsigned char uc = (unsigned char)*p;
        if (uc == ' ' || uc == '\t' || uc == '\r' || uc == '\n') {
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
                p++;
            }
            if (*p != '\0') {
                out[0] = '\0';
                return false;
            }
            break;
        }
        if (yt_at != NULL && (uc == '/' || uc == '?' || uc == '&')) {
            break;
        }
        if (!is_handle_char(uc) || len >= max_handle) {
            out[0] = '\0';
            return false;
        }
        out[1 + len++] = (char)uc;
        p++;
    }
    if (len == 0) {
        out[0] = '\0';
        return false;
    }
    out[1 + len] = '\0';
    return true;
}

bool youtube_channel_equals_ci(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return false;
    }
    if (a[0] == 'v' && a[1] == ':' && b[0] == 'v' && b[1] == ':') {
        return strcmp(a, b) == 0; /* YouTube video IDs are case-sensitive */
    }
    return str_equals_ci(a, b);
}

bool youtube_is_video_id(const char *clean_channel, char *vid_out, size_t vid_sz)
{
    if (clean_channel == NULL) {
        return false;
    }
    if (clean_channel[0] != 'v' || clean_channel[1] != ':') {
        return false;
    }
    const char *id = clean_channel + 2;
    if (!is_valid_vid11(id) || id[11] != '\0') {
        return false;
    }
    if (vid_out != NULL && vid_sz >= YT_VIDEO_ID_LEN) {
        memcpy(vid_out, id, 11);
        vid_out[11] = '\0';
    }
    return true;
}

int youtube_build_resolve_url_body(const char *clean_channel, const char *client_ver, char *out, size_t out_sz)
{
    if (clean_channel == NULL || clean_channel[0] != '@' || out == NULL || out_sz < 128) {
        return -1;
    }
    const char *ver = (client_ver != NULL && client_ver[0] != '\0') ? client_ver : YT_DEFAULT_CLIENT_VER;
    int n = snprintf(out, out_sz,
                     "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"%s\"}},"
                     "\"url\":\"https://www.youtube.com/%s/live\"}",
                     ver, clean_channel);
    if (n <= 0 || (size_t)n >= out_sz) {
        return -1;
    }
    return n;
}

int youtube_build_next_body(const char *video_id, const char *client_ver, char *out, size_t out_sz)
{
    if (!is_valid_vid11(video_id) || video_id[11] != '\0' || out == NULL || out_sz < 128) {
        return -1;
    }
    const char *ver = (client_ver != NULL && client_ver[0] != '\0') ? client_ver : YT_DEFAULT_CLIENT_VER;
    int n = snprintf(out, out_sz,
                     "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"%s\"}},"
                     "\"videoId\":\"%s\"}",
                     ver, video_id);
    if (n <= 0 || (size_t)n >= out_sz) {
        return -1;
    }
    return n;
}

int youtube_build_get_chat_body(const char *continuation, const char *client_ver, char *out, size_t out_sz)
{
    if (continuation == NULL || continuation[0] == '\0' || out == NULL || out_sz < 128) {
        return -1;
    }
    const char *ver = (client_ver != NULL && client_ver[0] != '\0') ? client_ver : YT_DEFAULT_CLIENT_VER;
    int n = snprintf(out, out_sz,
                     "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"%s\"}},"
                     "\"continuation\":\"%s\"}",
                     ver, continuation);
    if (n <= 0 || (size_t)n >= out_sz) {
        return -1;
    }
    return n;
}

void youtube_pick_author_color(const char *author, yt_author_role_t role, char out_hex[7])
{
    if (out_hex == NULL) {
        return;
    }
    switch (role) {
        case YT_ROLE_OWNER:
            memcpy(out_hex, "FFD600", 7);
            return;
        case YT_ROLE_MOD:
            memcpy(out_hex, "5E84F1", 7);
            return;
        case YT_ROLE_MEMBER:
            memcpy(out_hex, "2BA640", 7);
            return;
        case YT_ROLE_PAID:
            memcpy(out_hex, "FFB300", 7);
            return;
        default:
            break;
    }
    if (author == NULL || author[0] == '\0') {
        memcpy(out_hex, YT_DEFAULT_COLOR_HEX, 7);
        return;
    }
    static const char *const k_palette[8] = {
        "4FC3F7", "81C784", "FFB74D", "CE93D8",
        "F48FB1", "4DB6AC", "FFF176", "FF8A65"
    };
    uint32_t h = fnv1a_update(fnv1a_init(), author, strlen(author));
    memcpy(out_hex, k_palette[h & 7U], 7);
}

int youtube_format_recolor_line(const yt_chat_msg_t *msg, char *out, size_t out_sz)
{
    if (msg == NULL || out == NULL || out_sz < 16) {
        return -1;
    }
    const char *hex = (msg->color_hex[0] != '\0') ? msg->color_hex : YT_DEFAULT_COLOR_HEX;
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

uint32_t youtube_clamp_poll_ms(uint32_t raw_timeout_ms)
{
    if (raw_timeout_ms == 0U) {
        return YT_POLL_DEFAULT_MS;
    }
    if (raw_timeout_ms < YT_POLL_MIN_MS) {
        return YT_POLL_MIN_MS;
    }
    if (raw_timeout_ms > YT_POLL_MAX_MS) {
        return YT_POLL_MAX_MS;
    }
    return raw_timeout_ms;
}

/* =========================================================================
 * Lightweight streaming JSON lexer
 * ========================================================================= */

enum {
    JLEX_IDLE = 0,
    JLEX_IN_STR,
    JLEX_IN_NUM,
    JLEX_IN_PRIM
};

typedef void (*yt_jlex_cb_t)(yt_jtok_type_t tok, const char *str, size_t len,
                             uint8_t depth_after, void *user_data);

static void jlex_init(yt_json_lex_t *lex)
{
    memset(lex, 0, sizeof(*lex));
}

static bool jlex_in_object(const yt_json_lex_t *lex)
{
    if (lex->depth == 0 || lex->depth > YT_JSON_MAX_DEPTH) {
        return false;
    }
    uint8_t idx = (uint8_t)(lex->depth - 1U);
    return ((lex->obj_mask[idx >> 3] >> (idx & 7U)) & 1U) != 0U;
}

static void jlex_push_container(yt_json_lex_t *lex, bool is_obj)
{
    if (lex->depth < YT_JSON_MAX_DEPTH) {
        uint8_t idx = lex->depth;
        if (is_obj) {
            lex->obj_mask[idx >> 3] |= (uint8_t)(1U << (idx & 7U));
        } else {
            lex->obj_mask[idx >> 3] &= (uint8_t)~(1U << (idx & 7U));
        }
    }
    if (lex->depth < 255U) {
        lex->depth++;
    }
    lex->expect_value = false;
    lex->has_pending_key = false;
}

static void jlex_pop_container(yt_json_lex_t *lex)
{
    if (lex->depth > 0) {
        lex->depth--;
    }
    lex->expect_value = false;
    lex->has_pending_key = false;
}

static void jlex_append_char(yt_json_lex_t *lex, char c)
{
    if (lex->val_len + 1 < sizeof(lex->val_buf)) {
        lex->val_buf[lex->val_len++] = c;
        lex->val_buf[lex->val_len] = '\0';
    } else {
        lex->val_trunc = true;
    }
}

static void jlex_feed(yt_json_lex_t *lex, const char *data, size_t len,
                      yt_jlex_cb_t cb, void *user_data)
{
    for (size_t i = 0; i < len; i++) {
        char c = data[i];

        if (lex->state == JLEX_IN_STR) {
            if (lex->uni_rem > 0) {
                int hv = hex_val(c);
                if (hv < 0) {
                    lex->uni_rem = 0;
                    continue;
                }
                lex->uni_val = (uint16_t)((lex->uni_val << 4) | (uint16_t)hv);
                lex->uni_rem--;
                if (lex->uni_rem == 0) {
                    append_utf8_bmp(lex->val_buf, sizeof(lex->val_buf),
                                    &lex->val_len, &lex->val_trunc,
                                    lex->uni_val, false);
                }
                continue;
            }
            if (lex->in_escape) {
                lex->in_escape = false;
                switch (c) {
                    case '"':  jlex_append_char(lex, '"'); break;
                    case '\\': jlex_append_char(lex, '\\'); break;
                    case '/':  jlex_append_char(lex, '/'); break;
                    case 'b':  jlex_append_char(lex, ' '); break;
                    case 'f':  jlex_append_char(lex, ' '); break;
                    case 'n':  jlex_append_char(lex, ' '); break;
                    case 'r':  jlex_append_char(lex, ' '); break;
                    case 't':  jlex_append_char(lex, ' '); break;
                    case 'u':
                        lex->uni_rem = 4;
                        lex->uni_val = 0;
                        break;
                    default:
                        jlex_append_char(lex, c);
                        break;
                }
                continue;
            }
            if (c == '\\') {
                lex->in_escape = true;
                continue;
            }
            if (c == '"') {
                lex->state = JLEX_IDLE;
                lex->val_buf[lex->val_len] = '\0';
                if (jlex_in_object(lex) && !lex->expect_value) {
                    size_t kl = lex->val_len;
                    if (kl >= sizeof(lex->key_buf)) {
                        kl = sizeof(lex->key_buf) - 1;
                    }
                    memcpy(lex->key_buf, lex->val_buf, kl);
                    lex->key_buf[kl] = '\0';
                    lex->key_len = kl;
                    lex->has_pending_key = true;
                    cb(YT_JTOK_KEY, lex->key_buf, kl, lex->depth, user_data);
                } else {
                    cb(YT_JTOK_STRING, lex->val_buf, lex->val_len, lex->depth, user_data);
                    lex->expect_value = false;
                    lex->has_pending_key = false;
                }
                continue;
            }
            jlex_append_char(lex, c);
            continue;
        }

        if (lex->state == JLEX_IN_NUM || lex->state == JLEX_IN_PRIM) {
            bool is_num_ch = (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
            bool is_prim_ch = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            if ((lex->state == JLEX_IN_NUM && is_num_ch) ||
                (lex->state == JLEX_IN_PRIM && is_prim_ch)) {
                jlex_append_char(lex, c);
                continue;
            }
            yt_jtok_type_t tk = (lex->state == JLEX_IN_NUM) ? YT_JTOK_NUMBER : YT_JTOK_PRIMITIVE;
            lex->state = JLEX_IDLE;
            lex->val_buf[lex->val_len] = '\0';
            cb(tk, lex->val_buf, lex->val_len, lex->depth, user_data);
            lex->expect_value = false;
            lex->has_pending_key = false;
            /* fall through to process delimiter char `c` */
        }

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        }
        if (c == '"') {
            lex->state = JLEX_IN_STR;
            lex->in_escape = false;
            lex->uni_rem = 0;
            lex->val_len = 0;
            lex->val_buf[0] = '\0';
            lex->val_trunc = false;
        } else if (c == '{') {
            jlex_push_container(lex, true);
            cb(YT_JTOK_OBJ_START, NULL, 0, lex->depth, user_data);
        } else if (c == '}') {
            jlex_pop_container(lex);
            cb(YT_JTOK_OBJ_END, NULL, 0, lex->depth, user_data);
        } else if (c == '[') {
            jlex_push_container(lex, false);
            cb(YT_JTOK_ARR_START, NULL, 0, lex->depth, user_data);
        } else if (c == ']') {
            jlex_pop_container(lex);
            cb(YT_JTOK_ARR_END, NULL, 0, lex->depth, user_data);
        } else if (c == ':') {
            lex->expect_value = true;
        } else if (c == ',') {
            lex->expect_value = false;
            lex->has_pending_key = false;
        } else if ((c >= '0' && c <= '9') || c == '-') {
            lex->state = JLEX_IN_NUM;
            lex->val_len = 0;
            lex->val_trunc = false;
            jlex_append_char(lex, c);
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            lex->state = JLEX_IN_PRIM;
            lex->val_len = 0;
            lex->val_trunc = false;
            jlex_append_char(lex, c);
        }
    }
}

/* =========================================================================
 * A. resolve_url streaming parser
 * ========================================================================= */

static void resolve_on_tok(yt_jtok_type_t tok, const char *str, size_t len,
                           uint8_t depth_after, void *user_data)
{
    yt_resolve_parser_t *p = (yt_resolve_parser_t *)user_data;

    switch (tok) {
        case YT_JTOK_KEY:
            p->pending_watch = (len == 13 && strcmp(str, "watchEndpoint") == 0);
            p->pending_browse = (len == 14 && strcmp(str, "browseEndpoint") == 0);
            p->pending_vid = (p->watch_depth > 0 && len == 7 && strcmp(str, "videoId") == 0);
            break;

        case YT_JTOK_OBJ_START:
            if (p->pending_watch) {
                p->watch_depth = depth_after;
                p->saw_watch = true;
            }
            if (p->pending_browse) {
                p->saw_browse = true;
            }
            p->pending_watch = false;
            p->pending_browse = false;
            p->pending_vid = false;
            break;

        case YT_JTOK_OBJ_END:
            if (p->watch_depth > 0 && depth_after < p->watch_depth) {
                p->watch_depth = 0;
            }
            p->pending_watch = false;
            p->pending_browse = false;
            p->pending_vid = false;
            break;

        case YT_JTOK_STRING:
            if (p->pending_vid && len == 11 && is_valid_vid11(str)) {
                memcpy(p->video_id, str, 11);
                p->video_id[11] = '\0';
            }
            p->pending_vid = false;
            p->pending_watch = false;
            p->pending_browse = false;
            break;

        default:
            p->pending_watch = false;
            p->pending_browse = false;
            p->pending_vid = false;
            break;
    }
}

void youtube_resolve_parser_init(yt_resolve_parser_t *p)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
    jlex_init(&p->lex);
}

void youtube_resolve_parser_feed(yt_resolve_parser_t *p, const char *data, size_t len)
{
    if (p == NULL || data == NULL || len == 0) {
        return;
    }
    jlex_feed(&p->lex, data, len, resolve_on_tok, p);
}

yt_chan_status_t youtube_resolve_parser_status(const yt_resolve_parser_t *p)
{
    if (p == NULL) {
        return YT_CHAN_UNKNOWN;
    }
    if (p->saw_watch && p->video_id[0] != '\0') {
        return YT_CHAN_ONLINE;
    }
    if (p->saw_browse) {
        return YT_CHAN_OFFLINE;
    }
    return YT_CHAN_UNKNOWN;
}

/* =========================================================================
 * B. /live_chat HTML bootstrap streaming parser
 * ========================================================================= */

enum {
    BS_SCAN = 0,
    BS_KEY,
    BS_AFTER_KEY_WS,
    BS_WAIT_VAL_QUOTE,
    BS_VAL,
    BS_WAIT_OBJ_CONT_KEY,
    BS_OBJ_KEY
};

void youtube_bootstrap_parser_init(yt_bootstrap_parser_t *p)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
}

static bool bs_is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static void bs_commit_val(yt_bootstrap_parser_t *p)
{
    if (p->val_trunc || p->val_len == 0) {
        return;
    }
    if (p->tok_kind == 1) {
        if (p->val_len < sizeof(p->client_ver)) {
            memcpy(p->client_ver, p->val_buf, p->val_len + 1);
        }
    } else if (p->tok_kind == 2) {
        /* Ignore short sort-filter menu tokens (e.g. 44 chars in /next); keep real reload tokens (>= 100 chars) */
        if (p->val_len >= 100 && p->val_len < sizeof(p->reload_cont)) {
            memcpy(p->reload_cont, p->val_buf, p->val_len + 1);
            if (p->reload_count < 255U) {
                p->reload_count++;
            }
        }
    } else if (p->tok_kind == 3) {
        if (p->val_len < sizeof(p->inval_cont)) {
            memcpy(p->inval_cont, p->val_buf, p->val_len + 1);
        }
    }
}

void youtube_bootstrap_parser_feed(yt_bootstrap_parser_t *p, const char *data, size_t len)
{
    if (p == NULL || data == NULL || len == 0) {
        return;
    }

    for (size_t i = 0; i < len; i++) {
        char c = data[i];

        switch (p->state) {
            case BS_SCAN:
                if (c == '"') {
                    p->state = BS_KEY;
                    p->key_len = 0;
                    p->key_buf[0] = '\0';
                    p->in_escape = false;
                }
                break;

            case BS_KEY:
                if (p->in_escape) {
                    p->in_escape = false;
                    break;
                }
                if (c == '\\') {
                    p->in_escape = true;
                } else if (c == '"') {
                    p->key_buf[p->key_len] = '\0';
                    if (strcmp(p->key_buf, "INNERTUBE_CLIENT_VERSION") == 0) {
                        p->tok_kind = 1;
                        p->waiting_brace = false;
                        p->state = BS_AFTER_KEY_WS;
                    } else if (strcmp(p->key_buf, "reloadContinuationData") == 0) {
                        p->tok_kind = 2;
                        p->waiting_brace = true;
                        p->state = BS_AFTER_KEY_WS;
                    } else if (strcmp(p->key_buf, "invalidationContinuationData") == 0) {
                        p->tok_kind = 3;
                        p->waiting_brace = true;
                        p->state = BS_AFTER_KEY_WS;
                    } else {
                        p->state = BS_SCAN;
                    }
                } else if (p->key_len + 1 < sizeof(p->key_buf)) {
                    p->key_buf[p->key_len++] = c;
                } else {
                    p->key_buf[0] = '\0';
                    p->key_len = sizeof(p->key_buf) - 1;
                }
                break;

            case BS_AFTER_KEY_WS:
                if (bs_is_ws(c)) {
                    break;
                }
                if (c == ':') {
                    if (p->waiting_brace) {
                        p->state = BS_WAIT_OBJ_CONT_KEY;
                        p->brace_depth = 0;
                        p->waiting_cont_key = false;
                    } else {
                        p->state = BS_WAIT_VAL_QUOTE;
                    }
                } else if (c == '"') {
                    p->state = BS_KEY;
                    p->key_len = 0;
                    p->key_buf[0] = '\0';
                    p->tok_kind = 0;
                } else {
                    p->state = BS_SCAN;
                    p->tok_kind = 0;
                }
                break;

            case BS_WAIT_VAL_QUOTE:
                if (bs_is_ws(c)) {
                    break;
                }
                if (c == '"') {
                    p->state = BS_VAL;
                    p->val_len = 0;
                    p->val_buf[0] = '\0';
                    p->val_trunc = false;
                    p->in_escape = false;
                } else {
                    p->state = BS_SCAN;
                    p->tok_kind = 0;
                }
                break;

            case BS_VAL:
                if (p->in_escape) {
                    p->in_escape = false;
                    if (p->val_len + 1 < sizeof(p->val_buf)) {
                        p->val_buf[p->val_len++] = c;
                    } else {
                        p->val_trunc = true;
                    }
                    break;
                }
                if (c == '\\') {
                    p->in_escape = true;
                } else if (c == '"') {
                    p->val_buf[p->val_len] = '\0';
                    bs_commit_val(p);
                    p->state = BS_SCAN;
                    p->tok_kind = 0;
                } else if (p->val_len + 1 < sizeof(p->val_buf)) {
                    p->val_buf[p->val_len++] = c;
                } else {
                    p->val_trunc = true;
                }
                break;

            case BS_WAIT_OBJ_CONT_KEY:
                if (bs_is_ws(c)) {
                    break;
                }
                if (c == '{') {
                    p->brace_depth++;
                } else if (c == '}') {
                    if (p->brace_depth <= 1) {
                        p->state = BS_SCAN;
                        p->tok_kind = 0;
                        p->brace_depth = 0;
                    } else {
                        p->brace_depth--;
                    }
                } else if (c == '"') {
                    if (p->brace_depth == 0) {
                        p->state = BS_SCAN;
                        p->tok_kind = 0;
                    } else {
                        p->state = BS_OBJ_KEY;
                        p->key_len = 0;
                        p->key_buf[0] = '\0';
                        p->in_escape = false;
                    }
                } else if (p->brace_depth == 0) {
                    p->state = BS_SCAN;
                    p->tok_kind = 0;
                }
                break;

            case BS_OBJ_KEY:
                if (p->in_escape) {
                    p->in_escape = false;
                    break;
                }
                if (c == '\\') {
                    p->in_escape = true;
                } else if (c == '"') {
                    p->key_buf[p->key_len] = '\0';
                    if (p->brace_depth == 1 && strcmp(p->key_buf, "continuation") == 0) {
                        p->waiting_brace = false;
                        p->state = BS_AFTER_KEY_WS;
                    } else {
                        p->state = BS_WAIT_OBJ_CONT_KEY;
                    }
                } else if (p->key_len + 1 < sizeof(p->key_buf)) {
                    p->key_buf[p->key_len++] = c;
                } else {
                    p->key_buf[0] = '\0';
                    p->key_len = sizeof(p->key_buf) - 1;
                }
                break;

            default:
                p->state = BS_SCAN;
                break;
        }
    }
}

const char *youtube_bootstrap_get_continuation(const yt_bootstrap_parser_t *p)
{
    if (p == NULL) {
        return NULL;
    }
    if (p->reload_cont[0] != '\0') {
        return p->reload_cont;
    }
    if (p->inval_cont[0] != '\0') {
        return p->inval_cont;
    }
    return NULL;
}

const char *youtube_bootstrap_get_client_ver(const yt_bootstrap_parser_t *p)
{
    if (p == NULL || p->client_ver[0] == '\0') {
        return YT_DEFAULT_CLIENT_VER;
    }
    return p->client_ver;
}

/* =========================================================================
 * C. get_live_chat streaming JSON parser
 * ========================================================================= */

static void chat_clear_pending_flags(yt_chat_parser_t *p)
{
    p->pending_cont_obj = false;
    p->pending_cont_str = false;
    p->pending_timeout = false;
    p->pending_msg_obj = false;
    p->pending_author_obj = false;
    p->pending_message_obj = false;
    p->pending_runs_arr = false;
    p->pending_emoji_obj = false;
    p->pending_shortcuts_arr = false;
    p->pending_amount_obj = false;
    p->pending_badges_arr = false;
    p->want_id = false;
    p->want_author_text = false;
    p->want_run_text = false;
    p->want_amount_text = false;
    p->want_icon_type = false;
    p->want_custom_thumb = false;
}

static void chat_emit_cur_msg(yt_chat_parser_t *p)
{
    if (p->on_msg == NULL) {
        return;
    }
    if (p->cur_msg.user[0] == '\0') {
        return;
    }
    if (p->cur_msg.text[0] == '\0' && p->cur_amount[0] == '\0') {
        return;
    }

    yt_chat_msg_t out;
    memset(&out, 0, sizeof(out));
    snprintf(out.user, sizeof(out.user), "%s", p->cur_msg.user);

    yt_author_role_t role = p->cur_role;
    if (p->cur_amount[0] != '\0') {
        role = YT_ROLE_PAID;
        if (p->cur_msg.text[0] != '\0') {
            snprintf(out.text, sizeof(out.text), "[%.23s] %.133s", p->cur_amount, p->cur_msg.text);
        } else {
            snprintf(out.text, sizeof(out.text), "[%.23s]", p->cur_amount);
        }
    } else {
        snprintf(out.text, sizeof(out.text), "%s", p->cur_msg.text);
    }

    youtube_pick_author_color(out.user, role, out.color_hex);

    if (p->cur_has_id) {
        out.msg_hash = p->cur_id_hash;
    } else {
        uint32_t h = fnv1a_init();
        h = fnv1a_update(h, out.user, strlen(out.user));
        h = fnv1a_update(h, ":", 1);
        h = fnv1a_update(h, out.text, strlen(out.text));
        out.msg_hash = h;
    }
    p->msg_seq++;
    p->on_msg(&out, p->user_data);
}

static void chat_on_tok(yt_jtok_type_t tok, const char *str, size_t len,
                        uint8_t depth_after, void *user_data)
{
    yt_chat_parser_t *p = (yt_chat_parser_t *)user_data;

    switch (tok) {
        case YT_JTOK_KEY:
            chat_clear_pending_flags(p);
            if (p->cont_depth == 0 && p->msg_depth == 0) {
                if ((len == 28 && strcmp(str, "invalidationContinuationData") == 0) ||
                    (len == 21 && strcmp(str, "timedContinuationData") == 0)) {
                    p->pending_cont_obj = true;
                } else if (len == 27 && strcmp(str, "liveChatTextMessageRenderer") == 0) {
                    p->pending_msg_obj = true;
                    p->msg_is_paid = false;
                } else if (len == 27 && strcmp(str, "liveChatPaidMessageRenderer") == 0) {
                    p->pending_msg_obj = true;
                    p->msg_is_paid = true;
                }
            } else if (p->cont_depth > 0) {
                if (depth_after == p->cont_depth) {
                    if (len == 12 && strcmp(str, "continuation") == 0) {
                        p->pending_cont_str = true;
                    } else if (len == 9 && strcmp(str, "timeoutMs") == 0) {
                        p->pending_timeout = true;
                    }
                }
            } else if (p->msg_depth > 0) {
                if (depth_after == p->msg_depth) {
                    if (len == 2 && strcmp(str, "id") == 0) {
                        p->want_id = true;
                    } else if (len == 10 && strcmp(str, "authorName") == 0) {
                        p->pending_author_obj = true;
                    } else if (len == 7 && strcmp(str, "message") == 0) {
                        p->pending_message_obj = true;
                    } else if (len == 18 && strcmp(str, "purchaseAmountText") == 0) {
                        p->pending_amount_obj = true;
                    } else if (len == 12 && strcmp(str, "authorBadges") == 0) {
                        p->pending_badges_arr = true;
                    }
                } else if (p->author_depth > 0 && depth_after == p->author_depth &&
                           len == 10 && strcmp(str, "simpleText") == 0) {
                    p->want_author_text = true;
                } else if (p->amount_depth > 0 && depth_after == p->amount_depth &&
                           len == 10 && strcmp(str, "simpleText") == 0) {
                    p->want_amount_text = true;
                } else if (p->message_depth > 0) {
                    if (p->runs_depth == 0 && len == 4 && strcmp(str, "runs") == 0) {
                        p->pending_runs_arr = true;
                    } else if (p->runs_depth > 0 && p->emoji_depth == 0 &&
                               depth_after == (uint8_t)(p->runs_depth + 1U)) {
                        if (len == 4 && strcmp(str, "text") == 0) {
                            p->want_run_text = true;
                        } else if (len == 5 && strcmp(str, "emoji") == 0) {
                            p->pending_emoji_obj = true;
                        }
                    } else if (p->emoji_depth > 0 && p->shortcuts_depth == 0 &&
                               len == 9 && strcmp(str, "shortcuts") == 0) {
                        p->pending_shortcuts_arr = true;
                    }
                } else if (p->badges_depth > 0) {
                    if (len == 8 && strcmp(str, "iconType") == 0) {
                        p->want_icon_type = true;
                    } else if (len == 15 && strcmp(str, "customThumbnail") == 0) {
                        if (p->cur_role < YT_ROLE_MEMBER) {
                            p->cur_role = YT_ROLE_MEMBER;
                        }
                    }
                }
            }
            break;

        case YT_JTOK_OBJ_START:
            if (p->pending_cont_obj) {
                p->cont_depth = depth_after;
            } else if (p->pending_msg_obj) {
                p->msg_depth = depth_after;
                memset(&p->cur_msg, 0, sizeof(p->cur_msg));
                p->cur_role = p->msg_is_paid ? YT_ROLE_PAID : YT_ROLE_NORMAL;
                p->cur_amount[0] = '\0';
                p->cur_id_hash = 0;
                p->cur_has_id = false;
                p->author_depth = 0;
                p->message_depth = 0;
                p->runs_depth = 0;
                p->emoji_depth = 0;
                p->shortcuts_depth = 0;
                p->amount_depth = 0;
                p->badges_depth = 0;
            } else if (p->pending_author_obj) {
                p->author_depth = depth_after;
            } else if (p->pending_message_obj) {
                p->message_depth = depth_after;
            } else if (p->pending_emoji_obj) {
                p->emoji_depth = depth_after;
                p->emoji_shortcut_done = false;
            } else if (p->pending_amount_obj) {
                p->amount_depth = depth_after;
            }
            chat_clear_pending_flags(p);
            break;

        case YT_JTOK_OBJ_END:
            if (p->author_depth > 0 && depth_after < p->author_depth) p->author_depth = 0;
            if (p->amount_depth > 0 && depth_after < p->amount_depth) p->amount_depth = 0;
            if (p->emoji_depth > 0 && depth_after < p->emoji_depth) p->emoji_depth = 0;
            if (p->message_depth > 0 && depth_after < p->message_depth) p->message_depth = 0;
            if (p->cont_depth > 0 && depth_after < p->cont_depth) p->cont_depth = 0;
            if (p->msg_depth > 0 && depth_after < p->msg_depth) {
                chat_emit_cur_msg(p);
                p->msg_depth = 0;
            }
            chat_clear_pending_flags(p);
            break;

        case YT_JTOK_ARR_START:
            if (p->pending_runs_arr) {
                p->runs_depth = depth_after;
            } else if (p->pending_shortcuts_arr) {
                p->shortcuts_depth = depth_after;
            } else if (p->pending_badges_arr) {
                p->badges_depth = depth_after;
            }
            chat_clear_pending_flags(p);
            break;

        case YT_JTOK_ARR_END:
            if (p->shortcuts_depth > 0 && depth_after < p->shortcuts_depth) p->shortcuts_depth = 0;
            if (p->runs_depth > 0 && depth_after < p->runs_depth) p->runs_depth = 0;
            if (p->badges_depth > 0 && depth_after < p->badges_depth) p->badges_depth = 0;
            chat_clear_pending_flags(p);
            break;

        case YT_JTOK_STRING:
            if (p->pending_cont_str && len > 0 && len < sizeof(p->next_cont) && !p->lex.val_trunc) {
                memcpy(p->next_cont, str, len + 1);
                p->has_next_cont = true;
            } else if (p->want_id && len > 0) {
                p->cur_id_hash = fnv1a_update(fnv1a_init(), str, len);
                p->cur_has_id = true;
            } else if (p->want_author_text) {
                copy_sanitized_str(p->cur_msg.user, sizeof(p->cur_msg.user), str, len);
            } else if (p->want_amount_text) {
                copy_sanitized_str(p->cur_amount, sizeof(p->cur_amount), str, len);
            } else if (p->want_run_text) {
                append_sanitized_str(p->cur_msg.text, sizeof(p->cur_msg.text), str, len);
            } else if (p->shortcuts_depth > 0 && depth_after == p->shortcuts_depth && !p->emoji_shortcut_done) {
                append_sanitized_str(p->cur_msg.text, sizeof(p->cur_msg.text), str, len);
                p->emoji_shortcut_done = true;
            } else if (p->want_icon_type) {
                if (len == 5 && strcmp(str, "OWNER") == 0) {
                    p->cur_role = YT_ROLE_OWNER;
                } else if (len == 9 && strcmp(str, "MODERATOR") == 0) {
                    if (p->cur_role < YT_ROLE_MOD) {
                        p->cur_role = YT_ROLE_MOD;
                    }
                }
            }
            chat_clear_pending_flags(p);
            break;

        case YT_JTOK_NUMBER:
            if (p->pending_timeout && len > 0) {
                unsigned long v = strtoul(str, NULL, 10);
                p->timeout_ms = (uint32_t)v;
            }
            chat_clear_pending_flags(p);
            break;

        default:
            chat_clear_pending_flags(p);
            break;
    }

    /* Silence unused helper warning if compiler checks static usage */
    (void)append_sanitized_char;
}

void youtube_chat_parser_init(yt_chat_parser_t *p, yt_chat_msg_cb_t on_msg, void *user_data)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
    jlex_init(&p->lex);
    p->on_msg = on_msg;
    p->user_data = user_data;
    p->timeout_ms = YT_POLL_DEFAULT_MS;
}

void youtube_chat_parser_feed(yt_chat_parser_t *p, const char *data, size_t len)
{
    if (p == NULL || data == NULL || len == 0) {
        return;
    }
    jlex_feed(&p->lex, data, len, chat_on_tok, p);
}
