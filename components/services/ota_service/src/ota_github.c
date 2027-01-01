#include "ota_github.h"
#include "ota_service.h"
#include "wifi_service.h"
#include "sd_log_service.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "ota_github";

typedef enum {
    GH_FIELD_NONE = 0,
    GH_FIELD_TAG_NAME,
    GH_FIELD_DRAFT,
    GH_FIELD_PRERELEASE,
    GH_FIELD_ASSETS,
    GH_FIELD_ASSET_NAME,
    GH_FIELD_ASSET_SIZE,
    GH_FIELD_ASSET_URL
} gh_field_t;

/* ==== Comparacao SemVer (ignora sufixos de git-describe como -dirty e -N-gXXXX) ==== */

typedef struct {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
    char pre[32];
} semver_t;

static bool is_hex_str(const char *s, size_t len)
{
    if (len == 0U) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return false;
        }
    }
    return true;
}

static bool is_git_describe_suffix(const char *suffix)
{
    if (suffix == NULL || suffix[0] == '\0') {
        return false;
    }
    if (strcmp(suffix, "dirty") == 0) {
        return true;
    }
    /* Padrao git-describe: <digits>-g<hex>[-dirty] */
    const char *p = suffix;
    if (!isdigit((unsigned char)*p)) {
        return false;
    }
    while (isdigit((unsigned char)*p)) {
        p++;
    }
    if (p[0] != '-' || p[1] != 'g') {
        return false;
    }
    p += 2;
    const char *hex_start = p;
    while (*p != '\0' && *p != '-') {
        p++;
    }
    if (!is_hex_str(hex_start, (size_t)(p - hex_start))) {
        return false;
    }
    if (*p == '\0') {
        return true;
    }
    return (strcmp(p, "-dirty") == 0);
}

static bool parse_uint_prefix(const char **pp, uint32_t *out)
{
    const char *p = *pp;
    if (!isdigit((unsigned char)*p)) {
        return false;
    }
    uint32_t val = 0U;
    while (isdigit((unsigned char)*p)) {
        uint32_t d = (uint32_t)(*p - '0');
        if (val > (UINT32_MAX - d) / 10U) {
            val = UINT32_MAX;
        } else {
            val = val * 10U + d;
        }
        p++;
    }
    *pp = p;
    *out = val;
    return true;
}

static bool parse_semver(const char *s, semver_t *out)
{
    memset(out, 0, sizeof(*out));
    if (s == NULL) {
        return false;
    }
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    if (*s == 'v' || *s == 'V') {
        s++;
    }
    if (!parse_uint_prefix(&s, &out->major)) {
        return false;
    }
    if (*s == '.') {
        s++;
        if (!parse_uint_prefix(&s, &out->minor)) {
            return false;
        }
        if (*s == '.') {
            s++;
            if (!parse_uint_prefix(&s, &out->patch)) {
                return false;
            }
        }
    }
    /* Descarta build metadata "+..." */
    const char *plus = strchr(s, '+');
    size_t tail_len = (plus != NULL) ? (size_t)(plus - s) : strlen(s);

    if (tail_len > 1U && s[0] == '-') {
        char tail[40];
        size_t copy = tail_len - 1U;
        if (copy >= sizeof(tail)) {
            copy = sizeof(tail) - 1U;
        }
        memcpy(tail, s + 1, copy);
        tail[copy] = '\0';

        /* Trim de espacos finais */
        while (copy > 0U && (tail[copy - 1U] == ' ' || tail[copy - 1U] == '\t')) {
            tail[--copy] = '\0';
        }

        if (!is_git_describe_suffix(tail)) {
            /* Caso "1.0.0-rc.1-dirty" ou "1.0.0-rc.1-3-gabcdef": remove sufixo git final */
            char *dash = strrchr(tail, '-');
            if (dash != NULL && strcmp(dash + 1, "dirty") == 0) {
                *dash = '\0';
            }
            /* Checa novamente "-<digits>-g<hex>" no final */
            for (size_t i = 0; tail[i] != '\0'; i++) {
                if (tail[i] == '-' && is_git_describe_suffix(tail + i + 1)) {
                    tail[i] = '\0';
                    break;
                }
            }
            if (!is_git_describe_suffix(tail)) {
                size_t pre_len = strlen(tail);
                if (pre_len >= sizeof(out->pre)) {
                    pre_len = sizeof(out->pre) - 1U;
                }
                memcpy(out->pre, tail, pre_len);
                out->pre[pre_len] = '\0';
            }
        }
    }
    return true;
}

static bool is_all_digits(const char *s, size_t len)
{
    if (len == 0U) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (!isdigit((unsigned char)s[i])) {
            return false;
        }
    }
    return true;
}

static int compare_prerelease(const char *a, const char *b)
{
    if (a[0] == '\0' && b[0] == '\0') {
        return 0;
    }
    /* Estavel > pre-lancamento */
    if (a[0] == '\0') {
        return 1;
    }
    if (b[0] == '\0') {
        return -1;
    }

    const char *pa = a;
    const char *pb = b;
    while (*pa != '\0' && *pb != '\0') {
        const char *da = strchr(pa, '.');
        const char *db = strchr(pb, '.');
        size_t la = (da != NULL) ? (size_t)(da - pa) : strlen(pa);
        size_t lb = (db != NULL) ? (size_t)(db - pb) : strlen(pb);

        bool na = is_all_digits(pa, la);
        bool nb = is_all_digits(pb, lb);

        if (na && nb) {
            uint32_t va = 0U, vb = 0U;
            const char *ta = pa;
            const char *tb = pb;
            (void)parse_uint_prefix(&ta, &va);
            (void)parse_uint_prefix(&tb, &vb);
            if (va != vb) {
                return (va > vb) ? 1 : -1;
            }
        } else if (na != nb) {
            /* SemVer: identificador numerico < alfanumerico */
            return na ? -1 : 1;
        } else {
            size_t minl = (la < lb) ? la : lb;
            for (size_t i = 0; i < minl; i++) {
                int ca = tolower((unsigned char)pa[i]);
                int cb = tolower((unsigned char)pb[i]);
                if (ca != cb) {
                    return (ca > cb) ? 1 : -1;
                }
            }
            if (la != lb) {
                return (la > lb) ? 1 : -1;
            }
        }

        if (da == NULL && db == NULL) {
            return 0;
        }
        if (da == NULL) {
            return -1;
        }
        if (db == NULL) {
            return 1;
        }
        pa = da + 1;
        pb = db + 1;
    }
    if (*pa == '\0' && *pb == '\0') {
        return 0;
    }
    return (*pa != '\0') ? 1 : -1;
}

int ota_github_compare_versions(const char *remote_tag, const char *current_ver)
{
    semver_t r, c;
    if (!parse_semver(remote_tag, &r) || !parse_semver(current_ver, &c)) {
        return 0;
    }
    if (r.major != c.major) {
        return (r.major > c.major) ? 1 : -1;
    }
    if (r.minor != c.minor) {
        return (r.minor > c.minor) ? 1 : -1;
    }
    if (r.patch != c.patch) {
        return (r.patch > c.patch) ? 1 : -1;
    }
    return compare_prerelease(r.pre, c.pre);
}

/* ==== Parser JSON em streaming O(1) RAM (sem DOM/heap) ==== */

static bool ends_with(const char *s, const char *suffix)
{
    if (s == NULL || suffix == NULL) {
        return false;
    }
    size_t sl = strlen(s);
    size_t xl = strlen(suffix);
    if (sl < xl) {
        return false;
    }
    return (strcmp(s + (sl - xl), suffix) == 0);
}

static bool starts_with(const char *s, const char *prefix)
{
    if (s == NULL || prefix == NULL) {
        return false;
    }
    return (strncmp(s, prefix, strlen(prefix)) == 0);
}

static void parser_reset_asset(ota_gh_json_parser_t *p)
{
    p->asset_name[0] = '\0';
    p->asset_url[0] = '\0';
    p->asset_size = 0U;
}

static void parser_reset_release(ota_gh_json_parser_t *p)
{
    p->cur_tag[0] = '\0';
    p->cur_draft = false;
    p->cur_prerelease = false;
    p->cur_has_asset = false;
    memset(&p->cur_best, 0, sizeof(p->cur_best));
    parser_reset_asset(p);
}

static bool parser_top_is_obj(const ota_gh_json_parser_t *p)
{
    if (p->container_depth <= 0 || p->container_depth > 32) {
        return false;
    }
    return ((p->container_is_obj >> (p->container_depth - 1)) & 1U) != 0U;
}

static gh_field_t parser_classify_key(const ota_gh_json_parser_t *p)
{
    if (p->brace_depth == 1 && !p->in_assets_array) {
        if (strcmp(p->key_buf, "tag_name") == 0)   return GH_FIELD_TAG_NAME;
        if (strcmp(p->key_buf, "draft") == 0)      return GH_FIELD_DRAFT;
        if (strcmp(p->key_buf, "prerelease") == 0) return GH_FIELD_PRERELEASE;
        if (strcmp(p->key_buf, "assets") == 0)     return GH_FIELD_ASSETS;
    } else if (p->in_assets_array && p->brace_depth == 2) {
        if (strcmp(p->key_buf, "name") == 0)                 return GH_FIELD_ASSET_NAME;
        if (strcmp(p->key_buf, "size") == 0)                 return GH_FIELD_ASSET_SIZE;
        if (strcmp(p->key_buf, "browser_download_url") == 0) return GH_FIELD_ASSET_URL;
    }
    return GH_FIELD_NONE;
}

static void parser_append_str_char(ota_gh_json_parser_t *p, char ch)
{
    if (p->reading_key) {
        if (p->key_len + 1U < sizeof(p->key_buf)) {
            p->key_buf[p->key_len++] = ch;
            p->key_buf[p->key_len] = '\0';
        } else {
            /* Chave muito longa: marca como invalida */
            p->key_buf[0] = '\0';
        }
        return;
    }
    char *dst = NULL;
    size_t cap = 0U;
    switch ((gh_field_t)p->str_target) {
        case GH_FIELD_TAG_NAME:   dst = p->cur_tag;    cap = sizeof(p->cur_tag);    break;
        case GH_FIELD_ASSET_NAME: dst = p->asset_name; cap = sizeof(p->asset_name); break;
        case GH_FIELD_ASSET_URL:  dst = p->asset_url;  cap = sizeof(p->asset_url);  break;
        default: return;
    }
    if (p->val_len + 1U < cap) {
        dst[p->val_len++] = ch;
        dst[p->val_len] = '\0';
    } else {
        /* Truncamento de URL invalida a URL */
        if (p->str_target == GH_FIELD_ASSET_URL) {
            dst[0] = '\0';
        }
    }
}

static void parser_finish_primitive(ota_gh_json_parser_t *p)
{
    if (!p->in_prim) {
        return;
    }
    p->in_prim = false;
    p->prim_buf[p->prim_len] = '\0';
    switch ((gh_field_t)p->prim_target) {
        case GH_FIELD_DRAFT:
            p->cur_draft = (strcmp(p->prim_buf, "true") == 0);
            break;
        case GH_FIELD_PRERELEASE:
            p->cur_prerelease = (strcmp(p->prim_buf, "true") == 0);
            break;
        case GH_FIELD_ASSET_SIZE: {
            char *endp = NULL;
            unsigned long v = strtoul(p->prim_buf, &endp, 10);
            if (endp != p->prim_buf) {
                p->asset_size = (uint32_t)v;
            }
            break;
        }
        default:
            break;
    }
    p->prim_target = GH_FIELD_NONE;
    p->prim_len = 0U;
}

static void parser_finalize_asset(ota_gh_json_parser_t *p)
{
    if (!p->cur_has_asset &&
        p->asset_name[0] != '\0' &&
        p->asset_url[0] != '\0' &&
        starts_with(p->asset_name, p->asset_prefix) &&
        ends_with(p->asset_name, OTA_GITHUB_ASSET_SUFFIX) &&
        starts_with(p->asset_url, "https://")) {
        snprintf(p->cur_best.asset_name, sizeof(p->cur_best.asset_name), "%s", p->asset_name);
        snprintf(p->cur_best.download_url, sizeof(p->cur_best.download_url), "%s", p->asset_url);
        p->cur_best.asset_size = p->asset_size;
        p->cur_has_asset = true;
    }
    parser_reset_asset(p);
}

static void parser_finalize_release(ota_gh_json_parser_t *p)
{
    if (!p->found &&
        !p->cur_draft &&
        (p->include_prerelease || !p->cur_prerelease) &&
        p->cur_has_asset &&
        p->cur_tag[0] != '\0') {
        snprintf(p->cur_best.tag_name, sizeof(p->cur_best.tag_name), "%s", p->cur_tag);
        p->cur_best.is_prerelease = p->cur_prerelease;
        p->result = p->cur_best;
        p->found = true;
    }
    parser_reset_release(p);
}

void ota_gh_parser_init(ota_gh_json_parser_t *p, const char *asset_prefix, bool include_prerelease)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
    snprintf(p->asset_prefix, sizeof(p->asset_prefix), "%s",
             (asset_prefix != NULL && asset_prefix[0] != '\0') ? asset_prefix : OTA_GITHUB_ASSET_PREFIX);
    p->include_prerelease = include_prerelease;
}

bool ota_gh_parser_feed(ota_gh_json_parser_t *p, const char *chunk, size_t len)
{
    if (p == NULL || chunk == NULL || len == 0U || p->found) {
        return (p != NULL) ? p->found : false;
    }

    for (size_t i = 0; i < len && !p->found; i++) {
        unsigned char uc = (unsigned char)chunk[i];
        char c = (char)uc;

        if (p->in_string) {
            if (p->unicode_skip > 0U) {
                p->unicode_skip--;
                continue;
            }
            if (p->escape) {
                p->escape = false;
                char decoded = c;
                switch (c) {
                    case '"':  decoded = '"';  break;
                    case '\\': decoded = '\\'; break;
                    case '/':  decoded = '/';  break;
                    case 'b':  decoded = '\b'; break;
                    case 'f':  decoded = '\f'; break;
                    case 'n':  decoded = '\n'; break;
                    case 'r':  decoded = '\r'; break;
                    case 't':  decoded = '\t'; break;
                    case 'u':
                        p->unicode_skip = 4U;
                        continue;
                    default:
                        break;
                }
                parser_append_str_char(p, decoded);
                continue;
            }
            if (c == '\\') {
                p->escape = true;
                continue;
            }
            if (c == '"') {
                p->in_string = false;
                if (p->reading_key) {
                    p->reading_key = false;
                    p->cur_field = (uint8_t)parser_classify_key(p);
                } else {
                    p->str_target = GH_FIELD_NONE;
                    p->val_len = 0U;
                }
                continue;
            }
            parser_append_str_char(p, c);
            continue;
        }

        if (p->in_prim) {
            if (c == ',' || c == '}' || c == ']' || isspace(uc)) {
                parser_finish_primitive(p);
                /* Processa o delimitador abaixo */
            } else {
                if (p->prim_len + 1U < sizeof(p->prim_buf)) {
                    p->prim_buf[p->prim_len++] = c;
                }
                continue;
            }
        }

        if (isspace(uc)) {
            continue;
        }

        switch (c) {
            case '{':
                if (p->container_depth < 32) {
                    p->container_is_obj |= (1U << p->container_depth);
                }
                p->container_depth++;
                p->brace_depth++;
                p->after_colon = false;
                p->cur_field = GH_FIELD_NONE;
                if (p->in_assets_array && p->brace_depth == 2) {
                    parser_reset_asset(p);
                } else if (!p->in_assets_array && p->brace_depth == 1) {
                    parser_reset_release(p);
                }
                break;

            case '}':
                if (p->in_assets_array && p->brace_depth == 2) {
                    parser_finalize_asset(p);
                } else if (!p->in_assets_array && p->brace_depth == 1) {
                    parser_finalize_release(p);
                }
                if (p->brace_depth > 0) {
                    p->brace_depth--;
                }
                if (p->container_depth > 0) {
                    p->container_depth--;
                }
                p->after_colon = false;
                p->cur_field = GH_FIELD_NONE;
                break;

            case '[':
                if (p->container_depth < 32) {
                    p->container_is_obj &= ~(1U << p->container_depth);
                }
                p->container_depth++;
                p->bracket_depth++;
                if (p->brace_depth == 1 && !p->in_assets_array && p->cur_field == GH_FIELD_ASSETS) {
                    p->in_assets_array = true;
                    p->assets_bracket_depth = p->bracket_depth;
                }
                p->after_colon = false;
                p->cur_field = GH_FIELD_NONE;
                break;

            case ']':
                if (p->in_assets_array && p->bracket_depth == p->assets_bracket_depth) {
                    p->in_assets_array = false;
                    p->assets_bracket_depth = 0;
                }
                if (p->bracket_depth > 0) {
                    p->bracket_depth--;
                }
                if (p->container_depth > 0) {
                    p->container_depth--;
                }
                p->after_colon = false;
                p->cur_field = GH_FIELD_NONE;
                break;

            case ':':
                if (parser_top_is_obj(p)) {
                    p->after_colon = true;
                }
                break;

            case ',':
                p->after_colon = false;
                p->cur_field = GH_FIELD_NONE;
                break;

            case '"':
                p->in_string = true;
                p->escape = false;
                p->unicode_skip = 0U;
                p->val_len = 0U;
                if (parser_top_is_obj(p) && !p->after_colon) {
                    bool interesting_obj = (p->brace_depth == 1 && !p->in_assets_array) ||
                                           (p->in_assets_array && p->brace_depth == 2);
                    p->reading_key = interesting_obj;
                    p->key_len = 0U;
                    p->key_buf[0] = '\0';
                    p->str_target = GH_FIELD_NONE;
                } else {
                    p->reading_key = false;
                    gh_field_t f = (gh_field_t)p->cur_field;
                    if (f == GH_FIELD_TAG_NAME) {
                        p->cur_tag[0] = '\0';
                        p->str_target = (uint8_t)f;
                    } else if (f == GH_FIELD_ASSET_NAME) {
                        p->asset_name[0] = '\0';
                        p->str_target = (uint8_t)f;
                    } else if (f == GH_FIELD_ASSET_URL) {
                        p->asset_url[0] = '\0';
                        p->str_target = (uint8_t)f;
                    } else {
                        p->str_target = GH_FIELD_NONE;
                    }
                }
                break;

            default:
                /* Inicio de primitiva (numero, true, false, null) */
                p->in_prim = true;
                p->prim_len = 0U;
                p->prim_buf[p->prim_len++] = c;
                if (p->after_colon &&
                    (p->cur_field == GH_FIELD_DRAFT ||
                     p->cur_field == GH_FIELD_PRERELEASE ||
                     p->cur_field == GH_FIELD_ASSET_SIZE)) {
                    p->prim_target = p->cur_field;
                } else {
                    p->prim_target = GH_FIELD_NONE;
                }
                break;
        }
    }

    return p->found;
}

bool ota_gh_parser_get_result(const ota_gh_json_parser_t *p, ota_gh_release_t *out)
{
    if (p == NULL || !p->found) {
        return false;
    }
    if (out != NULL) {
        *out = p->result;
    }
    return true;
}

bool ota_github_parse_release_json(const char *json,
                                   size_t len,
                                   const char *asset_prefix,
                                   bool include_prerelease,
                                   ota_gh_release_t *out)
{
    if (json == NULL || len == 0U) {
        return false;
    }
    ota_gh_json_parser_t *p = (ota_gh_json_parser_t *)malloc(sizeof(*p));
    if (p == NULL) {
        return false;
    }
    ota_gh_parser_init(p, asset_prefix, include_prerelease);
    (void)ota_gh_parser_feed(p, json, len);
    bool ok = ota_gh_parser_get_result(p, out);
    free(p);
    return ok;
}

/* ==== Runtime ESP32 ==== */

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static ota_gh_status_t s_status = {0};
static bool s_wifi_acquired = false;
static volatile bool s_task_running = false;
static volatile bool s_cancel_req = false;
static bool s_reboot_pending = false;
static uint32_t s_reboot_due_ms = 0U;

static uint32_t gh_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void gh_set_state(ota_gh_state_t st, const char *msg)
{
    portENTER_CRITICAL(&s_mux);
    s_status.state = st;
    if (msg != NULL) {
        snprintf(s_status.message, sizeof(s_status.message), "%s", msg);
    }
    portEXIT_CRITICAL(&s_mux);
}

static void gh_release_wifi_if_owned(void)
{
    if (s_wifi_acquired) {
        wifi_service_disconnect();
        wifi_service_release();
        s_wifi_acquired = false;
    }
}

static const char *gh_img_err_msg(ota_image_check_result_t res)
{
    switch (res) {
        case OTA_IMG_ERR_TOO_SHORT: return "Cabecalho incompleto";
        case OTA_IMG_ERR_SIZE:      return "Tamanho de imagem invalido";
        case OTA_IMG_ERR_MAGIC:     return "Magic byte != 0xE9";
#if defined(CONFIG_IDF_TARGET_ESP32C6)
        case OTA_IMG_ERR_CHIP:      return "Chip != ESP32-C6";
#else
        case OTA_IMG_ERR_CHIP:      return "Chip != ESP32-S3";
#endif
        case OTA_IMG_ERR_APP_DESC:  return "esp_app_desc invalido";
        case OTA_IMG_ERR_PROJECT:   return "Projeto invalido";
        default:                    return "Imagem invalida";
    }
}

static bool gh_is_redirect_status(int code)
{
    return (code == 301 || code == 302 || code == 303 || code == 307 || code == 308);
}

#define OTA_GH_MAX_URL_LEN 1536U

typedef struct {
    char location[OTA_GH_MAX_URL_LEN];
    bool has_location;
} gh_redir_ctx_t;

static bool gh_eq_icase(const char *a, const char *b)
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

static esp_err_t gh_dl_event_handler(esp_http_client_event_t *evt)
{
    if (evt == NULL || evt->user_data == NULL) {
        return ESP_OK;
    }
    gh_redir_ctx_t *rctx = (gh_redir_ctx_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_HEADER &&
        evt->header_key != NULL && evt->header_value != NULL &&
        gh_eq_icase(evt->header_key, "Location")) {
        size_t vlen = strlen(evt->header_value);
        if (vlen > 0U && vlen < sizeof(rctx->location)) {
            memcpy(rctx->location, evt->header_value, vlen + 1U);
            rctx->has_location = true;
        }
    }
    return ESP_OK;
}

static void github_check_task(void *arg)
{
    (void)arg;
    bool include_pre = false;
    char current_ver[32] = {0};

    portENTER_CRITICAL(&s_mux);
    include_pre = s_status.include_prerelease;
    snprintf(current_ver, sizeof(current_ver), "%s", s_status.current_version);
    portEXIT_CRITICAL(&s_mux);

    if (!s_wifi_acquired) {
        if (!wifi_service_acquire()) {
            gh_set_state(OTA_GH_STATE_ERROR, "Falha ao iniciar Wi-Fi");
            goto done;
        }
        s_wifi_acquired = true;
    }

    if (s_cancel_req) {
        goto cancelled;
    }

    if (!wifi_service_is_connected()) {
        gh_set_state(OTA_GH_STATE_CONNECTING_WIFI, "Conectando ao Wi-Fi...");
        if (!wifi_service_connect_known_networks(8000U)) {
            if (s_cancel_req) {
                goto cancelled;
            }
            gh_release_wifi_if_owned();
            gh_set_state(OTA_GH_STATE_NO_WIFI, "Sem rede Wi-Fi conectada");
            goto done;
        }
    }

    if (s_cancel_req) {
        goto cancelled;
    }

    gh_set_state(OTA_GH_STATE_CHECKING, "Consultando GitHub...");

    const char *url = include_pre ? OTA_GITHUB_URL_RELEASES : OTA_GITHUB_URL_LATEST;
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 12000,
        .buffer_size = 2048,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
    };

    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        gh_set_state(OTA_GH_STATE_ERROR, "Falha ao criar cliente HTTPS");
        goto done;
    }

    (void)esp_http_client_set_header(cli, "User-Agent", "Esp32-System-OTA");
    (void)esp_http_client_set_header(cli, "Accept", "application/vnd.github+json");
    (void)esp_http_client_set_header(cli, "Accept-Encoding", "identity");

    char *rx = (char *)malloc(1024);
    ota_gh_json_parser_t *parser = (ota_gh_json_parser_t *)malloc(sizeof(*parser));
    if (rx == NULL || parser == NULL) {
        free(rx);
        free(parser);
        (void)esp_http_client_cleanup(cli);
        gh_set_state(OTA_GH_STATE_ERROR, "Sem memoria para consultar GitHub");
        goto done;
    }

    ota_gh_parser_init(parser, OTA_GITHUB_ASSET_PREFIX, include_pre);

    esp_err_t err = esp_http_client_open(cli, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GitHub API open failed: %s", esp_err_to_name(err));
        free(rx);
        free(parser);
        (void)esp_http_client_cleanup(cli);
        if (s_cancel_req) {
            goto cancelled;
        }
        gh_set_state(OTA_GH_STATE_ERROR, "Falha ao conectar no GitHub");
        goto done;
    }

    (void)esp_http_client_fetch_headers(cli);
    int code = esp_http_client_get_status_code(cli);
    if (code != 200) {
        char msg[80];
        if (code == 403 || code == 429) {
            snprintf(msg, sizeof(msg), "Limite da API GitHub (HTTP %d)", code);
        } else if (code == 404) {
            snprintf(msg, sizeof(msg), "Nenhuma release encontrada");
        } else {
            snprintf(msg, sizeof(msg), "Erro HTTP %d no GitHub", code);
        }
        ESP_LOGW(TAG, "%s", msg);
        (void)esp_http_client_close(cli);
        (void)esp_http_client_cleanup(cli);
        free(rx);
        free(parser);
        gh_set_state(OTA_GH_STATE_ERROR, msg);
        goto done;
    }

    bool found = false;
    while (!s_cancel_req) {
        int r = esp_http_client_read(cli, rx, 1024);
        if (r <= 0) {
            break;
        }
        if (ota_gh_parser_feed(parser, rx, (size_t)r)) {
            found = true;
            break;
        }
    }

    (void)esp_http_client_close(cli);
    (void)esp_http_client_cleanup(cli);
    free(rx);

    if (s_cancel_req) {
        free(parser);
        goto cancelled;
    }

    ota_gh_release_t rel;
    if (!found && !ota_gh_parser_get_result(parser, &rel)) {
        free(parser);
        gh_set_state(OTA_GH_STATE_ERROR, "Firmware desta placa nao encontrado");
        goto done;
    }
    (void)ota_gh_parser_get_result(parser, &rel);
    free(parser);

    int cmp = ota_github_compare_versions(rel.tag_name, current_ver);
    if (s_cancel_req) {
        goto cancelled;
    }
    portENTER_CRITICAL(&s_mux);
    s_status.release = rel;
    s_status.version_cmp = cmp;
    s_status.bytes_written = 0U;
    s_status.total_bytes = rel.asset_size;
    s_status.progress_pct = 0U;
    s_status.state = OTA_GH_STATE_READY;
    if (cmp > 0) {
        snprintf(s_status.message, sizeof(s_status.message), "Nova atualizacao disponivel");
    } else if (cmp == 0) {
        snprintf(s_status.message, sizeof(s_status.message), "Sistema atualizado");
    } else {
        snprintf(s_status.message, sizeof(s_status.message), "Versao local mais recente");
    }
    portEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "Latest release: %s (asset=%s, size=%u, pre=%d, cmp=%d)",
             rel.tag_name, rel.asset_name, (unsigned)rel.asset_size,
             (int)rel.is_prerelease, cmp);
    goto done;

cancelled:
    gh_release_wifi_if_owned();
    portENTER_CRITICAL(&s_mux);
    s_status.state = OTA_GH_STATE_IDLE;
    s_status.message[0] = '\0';
    portEXIT_CRITICAL(&s_mux);

done:
    s_cancel_req = false;
    s_task_running = false;
    vTaskDelete(NULL);
}

static void github_download_task(void *arg)
{
    (void)arg;
    ota_gh_release_t rel;
    portENTER_CRITICAL(&s_mux);
    rel = s_status.release;
    s_status.state = OTA_GH_STATE_DOWNLOADING;
    s_status.bytes_written = 0U;
    s_status.total_bytes = rel.asset_size;
    s_status.progress_pct = 0U;
    snprintf(s_status.message, sizeof(s_status.message), "Baixando firmware...");
    portEXIT_CRITICAL(&s_mux);

    const esp_partition_t *update_part = esp_ota_get_next_update_partition(NULL);
    if (update_part == NULL) {
        gh_set_state(OTA_GH_STATE_ERROR, "Particao OTA indisponivel");
        goto finish_task;
    }

    char *cur_url = (char *)malloc(OTA_GH_MAX_URL_LEN);
    gh_redir_ctx_t *rctx = (gh_redir_ctx_t *)calloc(1, sizeof(*rctx));
    if (cur_url == NULL || rctx == NULL) {
        free(cur_url);
        free(rctx);
        gh_set_state(OTA_GH_STATE_ERROR, "Sem memoria para iniciar download");
        goto finish_task;
    }
    snprintf(cur_url, OTA_GH_MAX_URL_LEN, "%s", rel.download_url);

    esp_http_client_handle_t cli = NULL;
    int64_t content_len = -1;
    int status_code = 0;
    bool opened_ok = false;

    for (int hop = 0; hop < 6 && !opened_ok; hop++) {
        bool do_next_hop = false;
        for (int attempt = 0; attempt < 2; attempt++) {
            ESP_LOGI(TAG, "Download hop %d (try %d): url_len=%u heap_int=%u max_blk=%u",
                     hop, attempt + 1, (unsigned)strlen(cur_url),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

            rctx->has_location = false;
            rctx->location[0] = '\0';

            esp_http_client_config_t cfg = {
                .url = cur_url,
                .method = HTTP_METHOD_GET,
                .timeout_ms = 25000,
                .buffer_size = 4096,
                .buffer_size_tx = 2048,
                .disable_auto_redirect = true,
                .event_handler = gh_dl_event_handler,
                .user_data = rctx,
                .crt_bundle_attach = esp_crt_bundle_attach,
                .keep_alive_enable = false,
            };

            cli = esp_http_client_init(&cfg);
            if (cli == NULL) {
                gh_set_state(OTA_GH_STATE_ERROR, "Falha ao criar cliente HTTPS");
                free(cur_url);
                free(rctx);
                goto finish_task;
            }

            (void)esp_http_client_set_header(cli, "User-Agent", "Esp32-System-OTA");
            (void)esp_http_client_set_header(cli, "Accept", "application/octet-stream");
            (void)esp_http_client_set_header(cli, "Accept-Encoding", "identity");

            esp_err_t err = esp_http_client_open(cli, 0);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Download open failed (hop %d try %d): %s",
                         hop, attempt + 1, esp_err_to_name(err));
                (void)esp_http_client_cleanup(cli);
                cli = NULL;
                if (attempt == 0) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                    continue;
                }
                gh_set_state(OTA_GH_STATE_ERROR, "Falha ao conectar no download");
                free(cur_url);
                free(rctx);
                goto finish_task;
            }

            content_len = esp_http_client_fetch_headers(cli);
            status_code = esp_http_client_get_status_code(cli);
            ESP_LOGI(TAG, "Download hop %d: status=%d content_len=%lld redir=%d",
                     hop, status_code, (long long)content_len, (int)rctx->has_location);

            if (content_len < 0 || status_code < 0) {
                int sock_errno = esp_http_client_get_errno(cli);
                ESP_LOGW(TAG, "Download fetch_headers failed (hop %d try %d): len=%lld status=%d errno=%d",
                         hop, attempt + 1, (long long)content_len, status_code, sock_errno);
                (void)esp_http_client_close(cli);
                (void)esp_http_client_cleanup(cli);
                cli = NULL;
                if (attempt == 0) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                    continue;
                }
                gh_set_state(OTA_GH_STATE_ERROR, "Falha TLS/rede no download");
                free(cur_url);
                free(rctx);
                goto finish_task;
            }

            if (gh_is_redirect_status(status_code)) {
                (void)esp_http_client_close(cli);
                (void)esp_http_client_cleanup(cli);
                cli = NULL;
                if (!rctx->has_location || !starts_with(rctx->location, "https://")) {
                    ESP_LOGE(TAG, "Invalid redirect target (has_loc=%d)", (int)rctx->has_location);
                    gh_set_state(OTA_GH_STATE_ERROR, "Falha ao redirecionar download");
                    free(cur_url);
                    free(rctx);
                    goto finish_task;
                }
                snprintf(cur_url, OTA_GH_MAX_URL_LEN, "%s", rctx->location);
                do_next_hop = true;
                break;
            }

            if (status_code == 200) {
                opened_ok = true;
                break;
            }

            char msg[80];
            snprintf(msg, sizeof(msg), "Erro HTTP %d no download", status_code);
            ESP_LOGE(TAG, "%s", msg);
            (void)esp_http_client_close(cli);
            (void)esp_http_client_cleanup(cli);
            cli = NULL;
            gh_set_state(OTA_GH_STATE_ERROR, msg);
            free(cur_url);
            free(rctx);
            goto finish_task;
        }
        if (!opened_ok && !do_next_hop) {
            break;
        }
    }

    free(cur_url);
    free(rctx);

    if (!opened_ok || cli == NULL || status_code != 200) {
        if (cli == NULL && !opened_ok) {
            gh_set_state(OTA_GH_STATE_ERROR, "Muitos redirects no download");
        }
        goto cleanup_cli;
    }

    int64_t expected_size = (content_len > 0) ? content_len : (int64_t)rel.asset_size;
    if (expected_size > 0 && expected_size > (int64_t)update_part->size) {
        gh_set_state(OTA_GH_STATE_ERROR, "Firmware maior que particao OTA");
        goto cleanup_cli;
    }

    portENTER_CRITICAL(&s_mux);
    s_status.total_bytes = (expected_size > 0) ? (uint32_t)expected_size : 0U;
    portEXIT_CRITICAL(&s_mux);

    uint8_t *buf = (uint8_t *)malloc(4096);
    if (buf == NULL) {
        gh_set_state(OTA_GH_STATE_ERROR, "Sem memoria para buffer OTA");
        goto cleanup_cli;
    }

    uint8_t hdr[OTA_IMG_HEADER_MIN_LEN];
    size_t hdr_filled = 0U;
    bool hdr_validated = false;
    bool ota_begun = false;
    esp_ota_handle_t ota_handle = 0;
    uint32_t written = 0U;
    char img_ver[32] = {0};

    while (true) {
        int r = esp_http_client_read(cli, (char *)buf, 4096);
        if (r < 0) {
            ESP_LOGE(TAG, "Download read error: %d", r);
            if (ota_begun) {
                (void)esp_ota_abort(ota_handle);
            }
            free(buf);
            gh_set_state(OTA_GH_STATE_ERROR, "Conexao interrompida no download");
            goto cleanup_cli;
        }
        if (r == 0) {
            if (!esp_http_client_is_complete_data_received(cli)) {
                ESP_LOGE(TAG, "Incomplete data received (%u/%u)",
                         (unsigned)written, (unsigned)expected_size);
                if (ota_begun) {
                    (void)esp_ota_abort(ota_handle);
                }
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, "Download incompleto");
                goto cleanup_cli;
            }
            break;
        }

        size_t offset = 0U;
        size_t chunk_len = (size_t)r;

        if (!hdr_validated) {
            size_t need = OTA_IMG_HEADER_MIN_LEN - hdr_filled;
            size_t copy = (chunk_len < need) ? chunk_len : need;
            memcpy(hdr + hdr_filled, buf, copy);
            hdr_filled += copy;
            offset = copy;

            if (hdr_filled < OTA_IMG_HEADER_MIN_LEN) {
                continue;
            }

            size_t check_total = (expected_size > 0) ? (size_t)expected_size : OTA_IMG_HEADER_MIN_LEN;
            ota_image_check_result_t chk = ota_service_validate_image_header(
                hdr, hdr_filled, check_total, update_part->size, img_ver, sizeof(img_ver));
            if (chk != OTA_IMG_OK) {
                ESP_LOGE(TAG, "Header check failed: %s", gh_img_err_msg(chk));
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, gh_img_err_msg(chk));
                goto cleanup_cli;
            }

            esp_err_t berr = esp_ota_begin(update_part,
                                           expected_size > 0 ? (size_t)expected_size : OTA_WITH_SEQUENTIAL_WRITES,
                                           &ota_handle);
            if (berr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(berr));
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, "Falha em esp_ota_begin");
                goto cleanup_cli;
            }
            ota_begun = true;
            hdr_validated = true;

            esp_err_t werr = esp_ota_write(ota_handle, hdr, hdr_filled);
            if (werr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_write header failed: %s", esp_err_to_name(werr));
                (void)esp_ota_abort(ota_handle);
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, "Falha ao gravar cabecalho");
                goto cleanup_cli;
            }
            written += (uint32_t)hdr_filled;
            gh_set_state(OTA_GH_STATE_DOWNLOADING, "Gravando firmware... Nao desligue!");
        }

        if (offset < chunk_len) {
            size_t rem = chunk_len - offset;
            if ((uint64_t)written + (uint64_t)rem > (uint64_t)update_part->size) {
                (void)esp_ota_abort(ota_handle);
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, "Firmware maior que particao OTA");
                goto cleanup_cli;
            }
            esp_err_t werr = esp_ota_write(ota_handle, buf + offset, rem);
            if (werr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(werr));
                (void)esp_ota_abort(ota_handle);
                free(buf);
                gh_set_state(OTA_GH_STATE_ERROR, "Falha ao gravar na Flash");
                goto cleanup_cli;
            }
            written += (uint32_t)rem;
        }

        uint8_t pct = 0U;
        if (expected_size > 0) {
            uint64_t calc = ((uint64_t)written * 100ULL) / (uint64_t)expected_size;
            pct = (uint8_t)(calc > 100ULL ? 100ULL : calc);
        }
        portENTER_CRITICAL(&s_mux);
        s_status.bytes_written = written;
        s_status.progress_pct = pct;
        portEXIT_CRITICAL(&s_mux);
    }

    free(buf);

    if (!ota_begun || written < OTA_IMG_HEADER_MIN_LEN ||
        (content_len > 0 && (int64_t)written != content_len)) {
        if (ota_begun) {
            (void)esp_ota_abort(ota_handle);
        }
        gh_set_state(OTA_GH_STATE_ERROR, "Download incompleto");
        goto cleanup_cli;
    }

    esp_err_t eerr = esp_ota_end(ota_handle);
    if (eerr != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(eerr));
        gh_set_state(OTA_GH_STATE_ERROR, "Falha de integridade SHA256");
        goto cleanup_cli;
    }

    esp_err_t serr = esp_ota_set_boot_partition(update_part);
    if (serr != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(serr));
        gh_set_state(OTA_GH_STATE_ERROR, "Falha ao ativar particao OTA");
        goto cleanup_cli;
    }

    (void)esp_http_client_close(cli);
    (void)esp_http_client_cleanup(cli);

    portENTER_CRITICAL(&s_mux);
    s_status.state = OTA_GH_STATE_SUCCESS;
    s_status.bytes_written = written;
    s_status.progress_pct = 100U;
    snprintf(s_status.message, sizeof(s_status.message), "Concluido! Reiniciando...");
    s_reboot_pending = true;
    s_reboot_due_ms = gh_now_ms() + OTA_REBOOT_DELAY_MS;
    portEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "GitHub OTA update succeeded (%u bytes, tag='%s', img_ver='%s')",
             (unsigned)written, rel.tag_name, img_ver);
    goto finish_task;

cleanup_cli:
    if (cli != NULL) {
        (void)esp_http_client_close(cli);
        (void)esp_http_client_cleanup(cli);
    }

finish_task:
    s_task_running = false;
    vTaskDelete(NULL);
}

bool ota_github_start_check(bool include_prerelease)
{
    if (ota_github_is_busy()) {
        return false;
    }
    ota_service_stop_log_session();
    ota_service_stop_ota();

    if (s_task_running) {
        return false;
    }

    /* Le bateria ANTES de ligar Wi-Fi (conflito ADC2_CH1 x Wi-Fi no ESP32-S3) */
    if (!s_wifi_acquired) {
        float vbat = 0.0f;
        if (!ota_service_check_battery_ok(&vbat)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Bateria baixa (%.2fV < 3.50V)", (double)vbat);
            portENTER_CRITICAL(&s_mux);
            s_status.state = OTA_GH_STATE_ERROR;
            s_status.include_prerelease = include_prerelease;
            snprintf(s_status.message, sizeof(s_status.message), "%s", msg);
            portEXIT_CRITICAL(&s_mux);
            ESP_LOGW(TAG, "%s", msg);
            return false;
        }
    }

    const esp_app_desc_t *desc = esp_app_get_description();
    portENTER_CRITICAL(&s_mux);
    memset(&s_status.release, 0, sizeof(s_status.release));
    s_status.include_prerelease = include_prerelease;
    s_status.version_cmp = 0;
    s_status.bytes_written = 0U;
    s_status.total_bytes = 0U;
    s_status.progress_pct = 0U;
    snprintf(s_status.current_version, sizeof(s_status.current_version), "%s",
             (desc != NULL) ? desc->version : "0.0.0");
    s_status.state = OTA_GH_STATE_CHECKING;
    snprintf(s_status.message, sizeof(s_status.message), "Iniciando verificacao...");
    s_cancel_req = false;
    s_task_running = true;
    portEXIT_CRITICAL(&s_mux);

    if (xTaskCreate(github_check_task, "ota_gh_chk", 8192, NULL, 4, NULL) != pdPASS) {
        s_task_running = false;
        gh_set_state(OTA_GH_STATE_ERROR, "Falha ao criar task de verificacao");
        ESP_LOGE(TAG, "Failed creating ota_gh_chk task");
        return false;
    }
    return true;
}

bool ota_github_start_install(void)
{
    portENTER_CRITICAL(&s_mux);
    bool can_start = (s_status.state == OTA_GH_STATE_READY) &&
                     !s_task_running &&
                     (s_status.release.download_url[0] != '\0');
    if (can_start) {
        s_status.state = OTA_GH_STATE_DOWNLOADING;
        s_status.bytes_written = 0U;
        s_status.total_bytes = s_status.release.asset_size;
        s_status.progress_pct = 0U;
        snprintf(s_status.message, sizeof(s_status.message), "Iniciando download...");
        s_task_running = true;
    }
    portEXIT_CRITICAL(&s_mux);

    if (!can_start) {
        return false;
    }

    if (xTaskCreate(github_download_task, "ota_gh_dl", 8192, NULL, 4, NULL) != pdPASS) {
        s_task_running = false;
        gh_set_state(OTA_GH_STATE_ERROR, "Falha ao criar task de download");
        ESP_LOGE(TAG, "Failed creating ota_gh_dl task");
        return false;
    }
    return true;
}

void ota_github_stop(void)
{
    if (ota_github_is_busy()) {
        return;
    }
    s_cancel_req = true;
    if (!s_task_running) {
        gh_release_wifi_if_owned();
        portENTER_CRITICAL(&s_mux);
        s_status.state = OTA_GH_STATE_IDLE;
        s_status.message[0] = '\0';
        portEXIT_CRITICAL(&s_mux);
    }
}

void ota_github_tick(uint32_t now_ms)
{
    bool do_reboot = false;
    portENTER_CRITICAL(&s_mux);
    if (s_reboot_pending && (uint32_t)(now_ms - s_reboot_due_ms) < 0x80000000U) {
        s_reboot_pending = false;
        do_reboot = true;
    }
    portEXIT_CRITICAL(&s_mux);

    if (do_reboot) {
        gh_release_wifi_if_owned();
        sd_log_service_flush_now(500);
        ESP_LOGI(TAG, "Restarting into GitHub OTA firmware...");
        esp_restart();
    }
}

void ota_github_get_status(ota_gh_status_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_mux);
    *out = s_status;
    portEXIT_CRITICAL(&s_mux);
}

bool ota_github_is_busy(void)
{
    ota_gh_state_t st;
    portENTER_CRITICAL(&s_mux);
    st = s_status.state;
    portEXIT_CRITICAL(&s_mux);
    return (st == OTA_GH_STATE_DOWNLOADING || st == OTA_GH_STATE_SUCCESS);
}

#else /* PC_SIMULATOR || HOST_TESTING */

static ota_gh_status_t s_sim_status = {0};
static bool s_sim_wifi_acquired = false;
static bool s_sim_no_wifi = false;
static char s_sim_current_ver[32] = "v1.0.0";
static uint32_t s_sim_last_tick_ms = 0U;

static void sim_release_wifi(void)
{
    if (s_sim_wifi_acquired) {
        wifi_service_disconnect();
        wifi_service_release();
        s_sim_wifi_acquired = false;
    }
}

bool ota_github_start_check(bool include_prerelease)
{
    if (ota_github_is_busy()) {
        return false;
    }
    ota_service_stop_log_session();
    ota_service_stop_ota();

    if (!s_sim_wifi_acquired) {
        float vbat = 0.0f;
        if (!ota_service_check_battery_ok(&vbat)) {
            s_sim_status.state = OTA_GH_STATE_ERROR;
            s_sim_status.include_prerelease = include_prerelease;
            snprintf(s_sim_status.message, sizeof(s_sim_status.message),
                     "Bateria baixa (%.2fV < 3.50V)", (double)vbat);
            return false;
        }
        if (!wifi_service_acquire()) {
            s_sim_status.state = OTA_GH_STATE_ERROR;
            snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Falha ao iniciar Wi-Fi");
            return false;
        }
        s_sim_wifi_acquired = true;
    }

    s_sim_status.include_prerelease = include_prerelease;
    snprintf(s_sim_status.current_version, sizeof(s_sim_status.current_version), "%s", s_sim_current_ver);
    s_sim_status.bytes_written = 0U;
    s_sim_status.progress_pct = 0U;

    if (s_sim_no_wifi) {
        sim_release_wifi();
        s_sim_status.state = OTA_GH_STATE_NO_WIFI;
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Sem rede Wi-Fi conectada");
        return true;
    }

    const char *tag = include_prerelease ? "v1.2.0-rc.1" : "v1.1.0";
    snprintf(s_sim_status.release.tag_name, sizeof(s_sim_status.release.tag_name), "%s", tag);
    snprintf(s_sim_status.release.asset_name, sizeof(s_sim_status.release.asset_name),
             "%s%s%s", OTA_GITHUB_ASSET_PREFIX, tag, OTA_GITHUB_ASSET_SUFFIX);
    snprintf(s_sim_status.release.download_url, sizeof(s_sim_status.release.download_url),
             "https://github.com/%s/releases/download/%s/%s",
             OTA_GITHUB_REPO, tag, s_sim_status.release.asset_name);
    s_sim_status.release.asset_size = 1480000U;
    s_sim_status.release.is_prerelease = include_prerelease;
    s_sim_status.total_bytes = s_sim_status.release.asset_size;
    s_sim_status.version_cmp = ota_github_compare_versions(tag, s_sim_current_ver);
    s_sim_status.state = OTA_GH_STATE_READY;
    if (s_sim_status.version_cmp > 0) {
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Nova atualizacao disponivel");
    } else if (s_sim_status.version_cmp == 0) {
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Sistema atualizado");
    } else {
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Versao local mais recente");
    }
    return true;
}

bool ota_github_start_install(void)
{
    if (s_sim_status.state != OTA_GH_STATE_READY) {
        return false;
    }
    s_sim_status.state = OTA_GH_STATE_DOWNLOADING;
    s_sim_status.bytes_written = 0U;
    s_sim_status.total_bytes = s_sim_status.release.asset_size;
    s_sim_status.progress_pct = 0U;
    s_sim_last_tick_ms = 0U;
    snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Gravando firmware... Nao desligue!");
    return true;
}

void ota_github_stop(void)
{
    if (ota_github_is_busy()) {
        return;
    }
    sim_release_wifi();
    s_sim_status.state = OTA_GH_STATE_IDLE;
    s_sim_status.message[0] = '\0';
}

void ota_github_tick(uint32_t now_ms)
{
    if (s_sim_status.state != OTA_GH_STATE_DOWNLOADING || s_sim_status.total_bytes == 0U) {
        return;
    }
    if (s_sim_last_tick_ms == 0U) {
        s_sim_last_tick_ms = now_ms;
        return;
    }
    if ((uint32_t)(now_ms - s_sim_last_tick_ms) < 250U) {
        return;
    }
    s_sim_last_tick_ms = now_ms;
    uint32_t step = s_sim_status.total_bytes / 10U;
    if (step == 0U) {
        step = 1U;
    }
    if (s_sim_status.bytes_written + step >= s_sim_status.total_bytes) {
        s_sim_status.bytes_written = s_sim_status.total_bytes;
        s_sim_status.progress_pct = 100U;
        s_sim_status.state = OTA_GH_STATE_SUCCESS;
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "Concluido! Reiniciando...");
    } else {
        s_sim_status.bytes_written += step;
        uint64_t calc = ((uint64_t)s_sim_status.bytes_written * 100ULL) / (uint64_t)s_sim_status.total_bytes;
        s_sim_status.progress_pct = (uint8_t)(calc > 100ULL ? 100ULL : calc);
    }
}

void ota_github_get_status(ota_gh_status_t *out)
{
    if (out != NULL) {
        *out = s_sim_status;
    }
}

bool ota_github_is_busy(void)
{
    return (s_sim_status.state == OTA_GH_STATE_DOWNLOADING || s_sim_status.state == OTA_GH_STATE_SUCCESS);
}

void ota_github_sim_set_no_wifi(bool no_wifi)
{
    s_sim_no_wifi = no_wifi;
}

void ota_github_sim_set_current_version(const char *ver)
{
    snprintf(s_sim_current_ver, sizeof(s_sim_current_ver), "%s",
             (ver != NULL && ver[0] != '\0') ? ver : "v1.0.0");
}

void ota_github_sim_abort_download(const char *reason)
{
    if (s_sim_status.state == OTA_GH_STATE_DOWNLOADING || s_sim_status.state == OTA_GH_STATE_SUCCESS) {
        s_sim_status.state = OTA_GH_STATE_ERROR;
        snprintf(s_sim_status.message, sizeof(s_sim_status.message), "%s",
                 (reason != NULL && reason[0] != '\0') ? reason : "Download cancelado");
        ESP_LOGW(TAG, "Simulated GitHub OTA aborted: %s", s_sim_status.message);
    }
}

#endif
