#ifndef YOUTUBE_PROTO_H
#define YOUTUBE_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YT_DEFAULT_CLIENT_VER   "2.20261222.00.00"
#define YT_RESOLVE_URL_ENDPOINT "https://www.youtube.com/youtubei/v1/navigation/resolve_url"
#define YT_NEXT_ENDPOINT        "https://www.youtube.com/youtubei/v1/next"
#define YT_GET_CHAT_ENDPOINT    "https://www.youtube.com/youtubei/v1/live_chat/get_live_chat"
#define YT_USER_AGENT           "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/125.0.0.0 Safari/537.36"

#define YT_MAX_CHANNEL_LEN      36
#define YT_VIDEO_ID_LEN         12
#define YT_MAX_CONT_LEN         1024
#define YT_MAX_VER_LEN          32
#define YT_MAX_USER_LEN         32
#define YT_MAX_MSG_LEN          160
#define YT_MAX_FEED_MSGS        24
#define YT_DEFAULT_COLOR_HEX    "F1F1F1"
#define YT_POLL_MIN_MS          1500U
#define YT_POLL_MAX_MS          3500U
#define YT_POLL_DEFAULT_MS      2500U

typedef enum {
    YT_CHAN_UNKNOWN = 0,
    YT_CHAN_OFFLINE,
    YT_CHAN_ONLINE
} yt_chan_status_t;

typedef enum {
    YT_ROLE_NORMAL = 0,
    YT_ROLE_MEMBER,
    YT_ROLE_MOD,
    YT_ROLE_OWNER,
    YT_ROLE_PAID
} yt_author_role_t;

typedef struct {
    char user[YT_MAX_USER_LEN];
    char color_hex[7];
    char text[YT_MAX_MSG_LEN];
    uint32_t msg_hash;
} yt_chat_msg_t;

typedef void (*yt_chat_msg_cb_t)(const yt_chat_msg_t *msg, void *user_data);

/* --- Streaming JSON mini-lexer base for resolve_url and get_live_chat --- */

#define YT_JSON_MAX_DEPTH 24

typedef enum {
    YT_JTOK_NONE = 0,
    YT_JTOK_OBJ_START,
    YT_JTOK_OBJ_END,
    YT_JTOK_ARR_START,
    YT_JTOK_ARR_END,
    YT_JTOK_KEY,
    YT_JTOK_STRING,
    YT_JTOK_NUMBER,
    YT_JTOK_PRIMITIVE
} yt_jtok_type_t;

typedef struct {
    uint8_t state;
    uint8_t depth;
    uint8_t obj_mask[(YT_JSON_MAX_DEPTH + 7) / 8]; /* 1 = object, 0 = array */
    bool expect_value;
    bool in_escape;
    uint8_t uni_rem;
    uint16_t uni_val;
    bool has_pending_key;
    char key_buf[48];
    size_t key_len;
    char val_buf[YT_MAX_CONT_LEN];
    size_t val_len;
    bool val_trunc;
} yt_json_lex_t;

/* --- resolve_url streaming parser --- */

typedef struct {
    yt_json_lex_t lex;
    uint8_t watch_depth;   /* >0 when inside "watchEndpoint": { ... } */
    bool saw_watch;
    bool saw_browse;
    bool pending_watch;
    bool pending_browse;
    bool pending_vid;
    char video_id[YT_VIDEO_ID_LEN];
} yt_resolve_parser_t;

/* --- /live_chat HTML bootstrap streaming parser --- */

typedef struct {
    uint8_t state;
    uint8_t match_idx;
    uint8_t tok_kind;      /* 0=none, 1=ver, 2=reload, 3=inval */
    uint8_t brace_depth;
    bool in_escape;
    char key_buf[32];
    size_t key_len;
    char val_buf[YT_MAX_CONT_LEN];
    size_t val_len;
    bool val_trunc;
    char client_ver[YT_MAX_VER_LEN];
    char reload_cont[YT_MAX_CONT_LEN];
    char inval_cont[YT_MAX_CONT_LEN];
    uint8_t reload_count;
    bool waiting_brace;
    bool waiting_cont_key;
} yt_bootstrap_parser_t;

/* --- get_live_chat streaming JSON parser --- */

typedef struct {
    yt_json_lex_t lex;
    yt_chat_msg_cb_t on_msg;
    void *user_data;

    /* Continuation tracking */
    uint8_t cont_depth;
    bool pending_cont_obj;
    bool pending_cont_str;
    bool pending_timeout;
    bool has_next_cont;
    char next_cont[YT_MAX_CONT_LEN];
    uint32_t timeout_ms;

    /* Message renderer tracking */
    uint8_t msg_depth;
    bool pending_msg_obj;
    bool msg_is_paid;
    uint8_t author_depth;
    bool pending_author_obj;
    uint8_t message_depth;
    bool pending_message_obj;
    uint8_t runs_depth;
    bool pending_runs_arr;
    uint8_t emoji_depth;
    bool pending_emoji_obj;
    uint8_t shortcuts_depth;
    bool pending_shortcuts_arr;
    bool emoji_shortcut_done;
    uint8_t amount_depth;
    bool pending_amount_obj;
    uint8_t badges_depth;
    bool pending_badges_arr;

    bool want_id;
    bool want_author_text;
    bool want_run_text;
    bool want_amount_text;
    bool want_icon_type;
    bool want_custom_thumb;

    yt_chat_msg_t cur_msg;
    yt_author_role_t cur_role;
    char cur_amount[24];
    uint32_t cur_id_hash;
    bool cur_has_id;
    uint32_t msg_seq;
} yt_chat_parser_t;

/* --- Pure helpers --- */

bool youtube_sanitize_channel(const char *in, char *out, size_t out_sz);
bool youtube_channel_equals_ci(const char *a, const char *b);
bool youtube_is_video_id(const char *clean_channel, char *vid_out, size_t vid_sz);
int youtube_build_resolve_url_body(const char *clean_channel, const char *client_ver, char *out, size_t out_sz);
int youtube_build_next_body(const char *video_id, const char *client_ver, char *out, size_t out_sz);
int youtube_build_get_chat_body(const char *continuation, const char *client_ver, char *out, size_t out_sz);
void youtube_pick_author_color(const char *author, yt_author_role_t role, char out_hex[7]);
int youtube_format_recolor_line(const yt_chat_msg_t *msg, char *out, size_t out_sz);
uint32_t youtube_clamp_poll_ms(uint32_t raw_timeout_ms);

/* --- Streaming parser APIs --- */

void youtube_resolve_parser_init(yt_resolve_parser_t *p);
void youtube_resolve_parser_feed(yt_resolve_parser_t *p, const char *data, size_t len);
yt_chan_status_t youtube_resolve_parser_status(const yt_resolve_parser_t *p);

void youtube_bootstrap_parser_init(yt_bootstrap_parser_t *p);
void youtube_bootstrap_parser_feed(yt_bootstrap_parser_t *p, const char *data, size_t len);
const char *youtube_bootstrap_get_continuation(const yt_bootstrap_parser_t *p);
const char *youtube_bootstrap_get_client_ver(const yt_bootstrap_parser_t *p);

void youtube_chat_parser_init(yt_chat_parser_t *p, yt_chat_msg_cb_t on_msg, void *user_data);
void youtube_chat_parser_feed(yt_chat_parser_t *p, const char *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* YOUTUBE_PROTO_H */
