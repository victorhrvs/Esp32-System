#ifndef OTA_GITHUB_H
#define OTA_GITHUB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OTA_GITHUB_REPO         "victorhrvs/Esp32-System"
#define OTA_GITHUB_URL_LATEST   "https://api.github.com/repos/victorhrvs/Esp32-System/releases/latest"
#define OTA_GITHUB_URL_RELEASES "https://api.github.com/repos/victorhrvs/Esp32-System/releases?per_page=5"

#if defined(CONFIG_IDF_TARGET_ESP32C6)
#define OTA_GITHUB_ASSET_PREFIX "esp32-c6-touch-lcd-1.47-"
#else
#define OTA_GITHUB_ASSET_PREFIX "esp32-s3-touch-lcd-1.47-"
#endif
#define OTA_GITHUB_ASSET_SUFFIX "-ota.bin"

typedef enum {
    OTA_GH_STATE_IDLE = 0,
    OTA_GH_STATE_CONNECTING_WIFI,
    OTA_GH_STATE_CHECKING,
    OTA_GH_STATE_READY,
    OTA_GH_STATE_DOWNLOADING,
    OTA_GH_STATE_SUCCESS,
    OTA_GH_STATE_NO_WIFI,
    OTA_GH_STATE_ERROR
} ota_gh_state_t;

typedef struct {
    char tag_name[32];
    char asset_name[80];
    char download_url[256];
    uint32_t asset_size;
    bool is_prerelease;
} ota_gh_release_t;

typedef struct {
    ota_gh_state_t state;
    bool include_prerelease;
    char current_version[32];
    ota_gh_release_t release;
    int version_cmp; /* >0: remota mais nova, 0: igual, <0: remota mais antiga */
    uint32_t bytes_written;
    uint32_t total_bytes;
    uint8_t progress_pct;
    char message[80];
} ota_gh_status_t;

typedef struct {
    char asset_prefix[40];
    bool include_prerelease;
    bool found;

    /* Estado lexico JSON */
    bool in_string;
    bool escape;
    uint8_t unicode_skip;
    bool in_prim;
    bool after_colon;
    bool reading_key;
    uint8_t str_target;  /* interno: ota_gh_field_t */
    uint8_t prim_target; /* interno: ota_gh_field_t */

    /* Pilha de containers (suporta profundidade ate 31) */
    int container_depth;
    uint32_t container_is_obj;
    int brace_depth;
    int bracket_depth;
    bool in_assets_array;
    int assets_bracket_depth;

    /* Buffers compactos de trabalho (zero alocacao dinamica) */
    char key_buf[24];
    size_t key_len;
    char prim_buf[16];
    size_t prim_len;

    /* Release e asset em parse */
    char cur_tag[32];
    bool cur_draft;
    bool cur_prerelease;
    bool cur_has_asset;
    ota_gh_release_t cur_best;

    char asset_name[80];
    char asset_url[256];
    uint32_t asset_size;
    size_t val_len;
    uint8_t cur_field; /* interno: ota_gh_field_t */

    /* Resultado final selecionado */
    ota_gh_release_t result;
} ota_gh_json_parser_t;

/* Funcoes puras (testaveis em Unity/host/PC Simulator) */
int ota_github_compare_versions(const char *remote_tag, const char *current_ver);
void ota_gh_parser_init(ota_gh_json_parser_t *p, const char *asset_prefix, bool include_prerelease);
bool ota_gh_parser_feed(ota_gh_json_parser_t *p, const char *chunk, size_t len);
bool ota_gh_parser_get_result(const ota_gh_json_parser_t *p, ota_gh_release_t *out);
bool ota_github_parse_release_json(const char *json,
                                   size_t len,
                                   const char *asset_prefix,
                                   bool include_prerelease,
                                   ota_gh_release_t *out);

/* Ciclo de vida e execucao assincrona */
bool ota_github_start_check(bool include_prerelease);
bool ota_github_start_install(void);
void ota_github_stop(void);
void ota_github_tick(uint32_t now_ms);
void ota_github_get_status(ota_gh_status_t *out);
bool ota_github_is_busy(void);

#if defined(PC_SIMULATOR) || defined(HOST_TESTING)
void ota_github_sim_set_no_wifi(bool no_wifi);
void ota_github_sim_set_current_version(const char *ver);
void ota_github_sim_abort_download(const char *reason);
#endif

#ifdef __cplusplus
}
#endif

#endif /* OTA_GITHUB_H */
