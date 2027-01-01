#include <stdio.h>
#include <string.h>
#include "unity.h"
#include "ota_service.h"
#include "ota_github.h"
#include "wifi_service.h"
#include "system_hal.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#endif

static uint32_t s_fake_now = 1000U;
static uint32_t s_fake_rng = 0x12345U;
static int s_http_starts = 0;
static int s_http_stops = 0;
static int s_restarts = 0;
static int s_ota_begins = 0;
static int s_ota_writes = 0;
static int s_ota_ends = 0;
static int s_ota_aborts = 0;
static int s_ota_set_boots = 0;
static int s_wifi_acquires = 0;
static float s_fake_vbat = 4.10f;
static bool s_fake_has_bat = true;

static uint32_t mock_rng(void)
{
    s_fake_rng = s_fake_rng * 1103515245U + 12345U;
    return s_fake_rng;
}
static uint32_t mock_now(void) { return s_fake_now; }
static bool mock_start_http(bool ota_en, bool log_en) { (void)ota_en; (void)log_en; s_http_starts++; return true; }
static void mock_stop_http(void) { s_http_stops++; }
static void mock_restart(void) { s_restarts++; }
static bool mock_ota_begin(size_t sz) { (void)sz; s_ota_begins++; return true; }
static bool mock_ota_write(const uint8_t *d, size_t l) { (void)d; (void)l; s_ota_writes++; return true; }
static bool mock_ota_end(void) { s_ota_ends++; return true; }
static void mock_ota_abort(void) { s_ota_aborts++; }
static bool mock_ota_set_boot(void) { s_ota_set_boots++; return true; }

static bool mock_wifi_init(void) { s_wifi_acquires++; return true; }
static void mock_wifi_deinit(void) {}
static bool mock_wifi_ap_start(const char *s, const char *p) { (void)s; (void)p; return true; }
static void mock_wifi_ap_stop(void) {}
static bool mock_wifi_mac(uint8_t m[6])
{
    m[0] = 0x68; m[1] = 0xEE; m[2] = 0x8F; m[3] = 0xDA; m[4] = 0xE1; m[5] = 0x40;
    return true;
}

static bool mock_hal(system_hal_info_t *out)
{
    out->has_battery = s_fake_has_bat;
    out->battery_voltage_v = s_fake_vbat;
    return true;
}

static void build_valid_header(uint8_t *buf, const char *proj_name, const char *ver)
{
    memset(buf, 0, OTA_IMG_HEADER_MIN_LEN);
    buf[0] = 0xE9U;
    buf[12] = (uint8_t)(OTA_EXPECTED_CHIP_ID & 0xFFU);
    buf[13] = (uint8_t)((OTA_EXPECTED_CHIP_ID >> 8) & 0xFFU);
    /* ESP_APP_DESC_MAGIC_WORD = 0xABCD5432 LE32 */
    buf[32] = 0x32U; buf[33] = 0x54U; buf[34] = 0xCDU; buf[35] = 0xABU;
    if (ver != NULL) {
        strncpy((char *)(buf + 48), ver, 31);
    }
    if (proj_name != NULL) {
        strncpy((char *)(buf + 80), proj_name, 31);
    }
}

static void setup_mocks(void)
{
    s_fake_now = 1000U;
    s_fake_rng = 0x12345U;
    s_http_starts = s_http_stops = s_restarts = 0;
    s_ota_begins = s_ota_writes = s_ota_ends = s_ota_aborts = s_ota_set_boots = 0;
    s_wifi_acquires = 0;
    s_fake_vbat = 4.10f;
    s_fake_has_bat = true;

    wifi_service_ops_t wops = {
        .init_stack = mock_wifi_init,
        .deinit_stack = mock_wifi_deinit,
        .start_softap = mock_wifi_ap_start,
        .stop_softap = mock_wifi_ap_stop,
        .get_mac = mock_wifi_mac,
    };
    wifi_service_set_ops(&wops);
    system_hal_set_provider(mock_hal);

    ota_service_ops_t oops = {
        .rng = mock_rng,
        .now_ms = mock_now,
        .start_http = mock_start_http,
        .stop_http = mock_stop_http,
        .restart_device = mock_restart,
        .ota_begin = mock_ota_begin,
        .ota_write = mock_ota_write,
        .ota_end = mock_ota_end,
        .ota_abort = mock_ota_abort,
        .ota_set_boot = mock_ota_set_boot,
    };
    ota_service_set_ops(&oops);
}

static void teardown_mocks(void)
{
    ota_service_stop_log_session();
    ota_service_stop_ota();
    ota_service_set_ops(NULL);
    system_hal_set_provider(NULL);
    wifi_service_set_ops(NULL);
}

TEST_CASE("ota_service gera credenciais WPA2 e PIN validos", "[ota_service]")
{
    setup_mocks();
    uint8_t mac[6] = {0x68, 0xEE, 0x8F, 0xDA, 0xE1, 0x40};
    ota_session_creds_t c;

    TEST_ASSERT_FALSE(ota_service_generate_credentials(NULL, mock_rng, &c));
    TEST_ASSERT_FALSE(ota_service_generate_credentials(mac, mock_rng, NULL));
    TEST_ASSERT_TRUE(ota_service_generate_credentials(mac, mock_rng, &c));

    TEST_ASSERT_EQUAL_STRING("ESP32-OTA-E140", c.ssid);
    TEST_ASSERT_EQUAL_STRING("192.168.4.1", c.ip);
    TEST_ASSERT_EQUAL_UINT32(OTA_WPA2_PASS_LEN, (uint32_t)strlen(c.password));
    TEST_ASSERT_EQUAL_UINT32(OTA_PIN_LEN, (uint32_t)strlen(c.pin));

    for (size_t i = 0; i < OTA_WPA2_PASS_LEN; i++) {
        char ch = c.password[i];
        TEST_ASSERT_TRUE(ch != '0' && ch != 'O' && ch != '1' && ch != 'I');
    }
    for (size_t i = 0; i < OTA_PIN_LEN; i++) {
        TEST_ASSERT_TRUE(c.pin[i] >= '0' && c.pin[i] <= '9');
    }
    teardown_mocks();
}

TEST_CASE("ota_service valida cabecalho .bin e fronteiras de tamanho", "[ota_service]")
{
    uint8_t hdr[OTA_IMG_HEADER_MIN_LEN];
    char ver[32];
    const size_t max_part = 4U * 1024U * 1024U;

    build_valid_header(hdr, OTA_EXPECTED_PROJECT_NAME, "1.2.3");
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_TOO_SHORT,
                      ota_service_validate_image_header(NULL, OTA_IMG_HEADER_MIN_LEN, 1024, max_part, ver, sizeof(ver)));
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_TOO_SHORT,
                      ota_service_validate_image_header(hdr, OTA_IMG_HEADER_MIN_LEN - 1, 1024, max_part, ver, sizeof(ver)));
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_SIZE,
                      ota_service_validate_image_header(hdr, sizeof(hdr), max_part + 1, max_part, ver, sizeof(ver)));
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_SIZE,
                      ota_service_validate_image_header(hdr, sizeof(hdr), 0, max_part, ver, sizeof(ver)));
    TEST_ASSERT_EQUAL(OTA_IMG_OK,
                      ota_service_validate_image_header(hdr, sizeof(hdr), max_part, max_part, ver, sizeof(ver)));
    TEST_ASSERT_EQUAL_STRING("1.2.3", ver);

    hdr[0] = 0xAAU;
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_MAGIC,
                      ota_service_validate_image_header(hdr, sizeof(hdr), 1024, max_part, NULL, 0));

    build_valid_header(hdr, OTA_EXPECTED_PROJECT_NAME, "1.0");
    hdr[12] = 0x05U; /* ESP32-C3 */
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_CHIP,
                      ota_service_validate_image_header(hdr, sizeof(hdr), 1024, max_part, NULL, 0));

    build_valid_header(hdr, OTA_EXPECTED_PROJECT_NAME, "1.0");
    hdr[32] = 0x00U;
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_APP_DESC,
                      ota_service_validate_image_header(hdr, sizeof(hdr), 1024, max_part, NULL, 0));

    build_valid_header(hdr, "esp32s3_unit_test", "1.0");
    TEST_ASSERT_EQUAL(OTA_IMG_ERR_PROJECT,
                      ota_service_validate_image_header(hdr, sizeof(hdr), 1024, max_part, NULL, 0));
}

TEST_CASE("ota_service checa bateria minima antes de ligar Wi-Fi", "[ota_service]")
{
    setup_mocks();

    s_fake_has_bat = true;
    s_fake_vbat = 3.49f;
    TEST_ASSERT_FALSE(ota_service_start_ota());
    TEST_ASSERT_EQUAL_INT(0, s_wifi_acquires);

    s_fake_vbat = 3.50f;
    TEST_ASSERT_TRUE(ota_service_start_ota());
    TEST_ASSERT_EQUAL_INT(1, s_wifi_acquires);
    ota_service_stop_ota();

    s_fake_has_bat = false;
    s_fake_vbat = 0.0f;
    TEST_ASSERT_TRUE(ota_service_start_ota());
    ota_service_stop_ota();

    teardown_mocks();
}

TEST_CASE("ota_service aplica lockout exatamente no 5o erro de PIN", "[ota_service]")
{
    setup_mocks();
    TEST_ASSERT_TRUE(ota_service_start_ota());
    ota_status_t st;
    ota_service_get_status(&st);

    TEST_ASSERT_FALSE(ota_service_pin_equals_const_time(st.creds.pin, NULL));
    TEST_ASSERT_FALSE(ota_service_pin_equals_const_time(st.creds.pin, "12345"));
    TEST_ASSERT_FALSE(ota_service_pin_equals_const_time(st.creds.pin, "1234567"));
    TEST_ASSERT_TRUE(ota_service_pin_equals_const_time(st.creds.pin, st.creds.pin));

    /* 4 erros ainda permitem o PIN correto */
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(401, ota_service_verify_pin_attempt("000000"));
    }
    TEST_ASSERT_EQUAL_INT(200, ota_service_verify_pin_attempt(st.creds.pin));

    /* 5o erro trava em OTA_STATE_LOCKED */
    TEST_ASSERT_EQUAL_INT(423, ota_service_verify_pin_attempt("999999"));
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_LOCKED, st.state);
    TEST_ASSERT_FALSE(wifi_service_is_active());

    /* Mesmo enviando PIN correto apos travar, continua bloqueado */
    TEST_ASSERT_EQUAL_INT(423, ota_service_verify_pin_attempt(st.creds.pin));

    teardown_mocks();
}

TEST_CASE("ota_service controla timeout com wraparound uint32_t", "[ota_service]")
{
    uint32_t last = 0xFFFFF000U;
    TEST_ASSERT_FALSE(ota_service_is_session_expired(last + OTA_INACTIVITY_TIMEOUT_MS - 1U,
                                                     last, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_READY));
    TEST_ASSERT_TRUE(ota_service_is_session_expired(last + OTA_INACTIVITY_TIMEOUT_MS,
                                                    last, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_READY));
    TEST_ASSERT_TRUE(ota_service_is_session_expired(last + OTA_INACTIVITY_TIMEOUT_MS,
                                                    last, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_LOG_ACTIVE));
    TEST_ASSERT_FALSE(ota_service_is_session_expired(last + OTA_INACTIVITY_TIMEOUT_MS + 1000U,
                                                     last, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_UPLOADING));
    TEST_ASSERT_FALSE(ota_service_is_session_expired(last + OTA_INACTIVITY_TIMEOUT_MS + 1000U,
                                                     last, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_SUCCESS));
    /* Timestamp stale (now < last_activity) nao pode sofrer underflow e expirar na hora */
    TEST_ASSERT_FALSE(ota_service_is_session_expired(34900U, 34972U, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_READY));
    TEST_ASSERT_FALSE(ota_service_is_session_expired(34900U, 34972U, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_LOG_ACTIVE));
    TEST_ASSERT_FALSE(ota_service_is_session_expired(0x00000010U, 0x00000050U, OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_SD_LOGS_ACTIVE));
}

TEST_CASE("ota_service faz upload fragmentado, agenda reboot e persiste one-shot", "[ota_service]")
{
    setup_mocks();
    TEST_ASSERT_TRUE(ota_service_start_ota());
    ota_status_t st;
    ota_service_get_status(&st);

    uint8_t img[400];
    build_valid_header(img, OTA_EXPECTED_PROJECT_NAME, "2.0.0");
    memset(img + OTA_IMG_HEADER_MIN_LEN, 0x5A, sizeof(img) - OTA_IMG_HEADER_MIN_LEN);

    TEST_ASSERT_EQUAL_INT(200, ota_service_handle_upload_begin(st.creds.pin, sizeof(img), 4U * 1024U * 1024U, true));
    TEST_ASSERT_TRUE(ota_service_is_busy());

    /* Fragmentado abaixo e acima de 288 bytes */
    TEST_ASSERT_EQUAL_INT(200, ota_service_handle_upload_chunk(img, 100));
    TEST_ASSERT_EQUAL_INT(0, s_ota_begins);
    TEST_ASSERT_EQUAL_INT(200, ota_service_handle_upload_chunk(img + 100, sizeof(img) - 100));
    TEST_ASSERT_EQUAL_INT(1, s_ota_begins);
    TEST_ASSERT_EQUAL_INT(200, ota_service_handle_upload_finish());
    TEST_ASSERT_EQUAL_INT(1, s_ota_ends);
    TEST_ASSERT_EQUAL_INT(1, s_ota_set_boots);

    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_SUCCESS, st.state);
    TEST_ASSERT_EQUAL_UINT8(100, st.progress_pct);

    /* Reboot dispara apos OTA_REBOOT_DELAY_MS */
    ota_service_tick(s_fake_now + OTA_REBOOT_DELAY_MS - 1U);
    TEST_ASSERT_EQUAL_INT(0, s_restarts);
    ota_service_tick(s_fake_now + OTA_REBOOT_DELAY_MS);
    TEST_ASSERT_EQUAL_INT(1, s_restarts);

    /* One-shot consumido na primeira leitura e servidor nao sobe duas vezes */
    TEST_ASSERT_TRUE(ota_service_boot_prepare_log_capture());
    TEST_ASSERT_TRUE(ota_service_boot_start_pending_log_server());
    TEST_ASSERT_TRUE(ota_service_is_log_active());
    TEST_ASSERT_FALSE(ota_service_boot_start_pending_log_server());
    TEST_ASSERT_FALSE(ota_service_boot_prepare_log_capture());

    teardown_mocks();
}

TEST_CASE("ota_log_ring preserva bytes mais recentes no wraparound", "[ota_service]")
{
    ota_log_ring_t r = {0};
    TEST_ASSERT_FALSE(ota_log_ring_init(&r, 0));
    TEST_ASSERT_TRUE(ota_log_ring_init(&r, 10));

    ota_log_ring_write(&r, (const uint8_t *)"ABCDE", 5);
    uint64_t cur = 0;
    uint8_t out[16] = {0};
    size_t n = ota_log_ring_read(&r, &cur, out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(5, (uint32_t)n);
    TEST_ASSERT_EQUAL_MEMORY("ABCDE", out, 5);
    TEST_ASSERT_EQUAL_UINT32(5, (uint32_t)cur);

    /* Escreve mais 10 bytes causando wraparound */
    ota_log_ring_write(&r, (const uint8_t *)"0123456789", 10);
    uint64_t stale = 0;
    n = ota_log_ring_read(&r, &stale, out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(10, (uint32_t)n);
    TEST_ASSERT_EQUAL_MEMORY("0123456789", out, 10);
    TEST_ASSERT_EQUAL_UINT32(15, (uint32_t)stale);

    ota_log_ring_deinit(&r);
}

/* ==== Testes unitarios do cliente OTA via GitHub ==== */

TEST_CASE("ota_github compare_versions SemVer e sufixos git-describe", "[ota_service][ota_github]")
{
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("v1.0.0", "1.0.0"));
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("v1.0.0", "v1.0.0-dirty"));
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("v1.0.0", "v1.0.0-3-gabcdef"));
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("v1.0.0", "1.0.0-12-g1234abc-dirty"));

    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v1.0.1", "v1.0.0"));
    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v1.1.0", "v1.0.9"));
    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v2.0.0", "v1.9.9"));
    TEST_ASSERT_LESS_THAN_INT(0, ota_github_compare_versions("v1.0.0", "v1.0.1"));

    /* Estavel > pre-lancamento da mesma base */
    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v1.2.0", "v1.2.0-rc.1"));
    TEST_ASSERT_LESS_THAN_INT(0, ota_github_compare_versions("v1.2.0-beta.1", "v1.2.0"));

    /* Ordem de pre-lancamentos (numerico rc.10 > rc.2) */
    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v1.2.0-rc.1", "v1.2.0-beta.9"));
    TEST_ASSERT_GREATER_THAN_INT(0, ota_github_compare_versions("v1.2.0-rc.10", "v1.2.0-rc.2"));
    TEST_ASSERT_LESS_THAN_INT(0, ota_github_compare_versions("v1.2.0-alpha.1", "v1.2.0-beta.1"));

    /* Entradas invalidas */
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions(NULL, "1.0.0"));
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("v1.0.0", NULL));
    TEST_ASSERT_EQUAL_INT(0, ota_github_compare_versions("", "1.0.0"));
}

static const char *s_gh_latest_json =
    "{"
    "\"tag_name\":\"v1.2.3\","
    "\"draft\":false,"
    "\"prerelease\":false,"
    "\"author\":{\"login\":\"victorhrvs\"},"
    "\"body\":\"Notas com \\\"aspas\\\" e \\u00e7 e barras \\\\ ok\","
    "\"assets\":["
    "{\"name\":\"esp32-s3-touch-lcd-1.47-v1.2.3-merged.bin\",\"size\":2000000,\"uploader\":{\"login\":\"bot\"},\"browser_download_url\":\"https://github.com/victorhrvs/Esp32-System/releases/download/v1.2.3/esp32-s3-touch-lcd-1.47-v1.2.3-merged.bin\"},"
    "{\"name\":\"esp32-s3-touch-lcd-1.47-v1.2.3-ota.bin\",\"size\":1543210,\"uploader\":{\"login\":\"bot\"},\"browser_download_url\":\"https://github.com/victorhrvs/Esp32-System/releases/download/v1.2.3/esp32-s3-touch-lcd-1.47-v1.2.3-ota.bin\"},"
    "{\"name\":\"esp32-c6-touch-lcd-1.47-v1.2.3-ota.bin\",\"size\":1432100,\"uploader\":{\"login\":\"bot\"},\"browser_download_url\":\"https://github.com/victorhrvs/Esp32-System/releases/download/v1.2.3/esp32-c6-touch-lcd-1.47-v1.2.3-ota.bin\"}"
    "]"
    "}";

TEST_CASE("ota_github parser /releases/latest seleciona S3 ou C6", "[ota_service][ota_github]")
{
    ota_gh_release_t rel;
    TEST_ASSERT_TRUE(ota_github_parse_release_json(
        s_gh_latest_json, strlen(s_gh_latest_json), "esp32-s3-touch-lcd-1.47-", false, &rel));
    TEST_ASSERT_EQUAL_STRING("v1.2.3", rel.tag_name);
    TEST_ASSERT_EQUAL_STRING("esp32-s3-touch-lcd-1.47-v1.2.3-ota.bin", rel.asset_name);
    TEST_ASSERT_EQUAL_UINT32(1543210U, rel.asset_size);
    TEST_ASSERT_FALSE(rel.is_prerelease);

    TEST_ASSERT_TRUE(ota_github_parse_release_json(
        s_gh_latest_json, strlen(s_gh_latest_json), "esp32-c6-touch-lcd-1.47-", false, &rel));
    TEST_ASSERT_EQUAL_STRING("v1.2.3", rel.tag_name);
    TEST_ASSERT_EQUAL_STRING("esp32-c6-touch-lcd-1.47-v1.2.3-ota.bin", rel.asset_name);
    TEST_ASSERT_EQUAL_UINT32(1432100U, rel.asset_size);
    TEST_ASSERT_FALSE(rel.is_prerelease);
}

TEST_CASE("ota_github parser /releases ignora draft e respeita include_prerelease", "[ota_service][ota_github]")
{
    const char *json =
        "["
        "{\"tag_name\":\"v2.0.0-draft\",\"draft\":true,\"prerelease\":false,\"assets\":["
        "{\"name\":\"esp32-s3-touch-lcd-1.47-v2.0.0-draft-ota.bin\",\"size\":1000,\"browser_download_url\":\"https://github.com/x/d.bin\"}"
        "]},"
        "{\"tag_name\":\"v1.5.0-rc.1\",\"draft\":false,\"prerelease\":true,\"assets\":["
        "{\"name\":\"esp32-s3-touch-lcd-1.47-v1.5.0-rc.1-ota.bin\",\"size\":1500000,\"browser_download_url\":\"https://github.com/x/rc.bin\"}"
        "]},"
        "{\"tag_name\":\"v1.4.0\",\"draft\":false,\"prerelease\":false,\"assets\":["
        "{\"name\":\"esp32-s3-touch-lcd-1.47-v1.4.0-ota.bin\",\"size\":1400000,\"browser_download_url\":\"https://github.com/x/st.bin\"}"
        "]}"
        "]";

    ota_gh_release_t rel;
    TEST_ASSERT_TRUE(ota_github_parse_release_json(
        json, strlen(json), "esp32-s3-touch-lcd-1.47-", false, &rel));
    TEST_ASSERT_EQUAL_STRING("v1.4.0", rel.tag_name);
    TEST_ASSERT_FALSE(rel.is_prerelease);

    TEST_ASSERT_TRUE(ota_github_parse_release_json(
        json, strlen(json), "esp32-s3-touch-lcd-1.47-", true, &rel));
    TEST_ASSERT_EQUAL_STRING("v1.5.0-rc.1", rel.tag_name);
    TEST_ASSERT_TRUE(rel.is_prerelease);
    TEST_ASSERT_EQUAL_UINT32(1500000U, rel.asset_size);
}

TEST_CASE("ota_github parser streaming byte-a-byte e asset ausente", "[ota_service][ota_github]")
{
    static ota_gh_json_parser_t p;
    ota_gh_parser_init(&p, "esp32-c6-touch-lcd-1.47-", false);
    size_t n = strlen(s_gh_latest_json);
    bool found = false;
    for (size_t i = 0; i < n; i++) {
        if (ota_gh_parser_feed(&p, s_gh_latest_json + i, 1)) {
            found = true;
            break;
        }
    }
    TEST_ASSERT_TRUE(found);
    ota_gh_release_t rel;
    TEST_ASSERT_TRUE(ota_gh_parser_get_result(&p, &rel));
    TEST_ASSERT_EQUAL_STRING("esp32-c6-touch-lcd-1.47-v1.2.3-ota.bin", rel.asset_name);

    /* Asset de outra placa inexistente */
    TEST_ASSERT_FALSE(ota_github_parse_release_json(
        s_gh_latest_json, n, "esp32-p4-touch-lcd-1.47-", false, &rel));
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static int local_http_call(esp_http_client_method_t method,
                           const char *path,
                           const char *pin,
                           const uint8_t *body,
                           size_t body_len,
                           char *resp_buf,
                           size_t resp_sz)
{
    if (resp_buf != NULL && resp_sz > 0) {
        resp_buf[0] = '\0';
    }
    char url[96];
    snprintf(url, sizeof(url), "http://127.0.0.1%s", path);

    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = 5000,
        .disable_auto_redirect = true,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return -1;
    }
    if (pin != NULL) {
        esp_http_client_set_header(cli, "X-OTA-Pin", pin);
    }
    esp_err_t err = esp_http_client_open(cli, (int)body_len);
    if (err != ESP_OK) {
        esp_http_client_cleanup(cli);
        return -1;
    }
    if (body != NULL && body_len > 0) {
        int wr = esp_http_client_write(cli, (const char *)body, (int)body_len);
        if (wr != (int)body_len) {
            esp_http_client_close(cli);
            esp_http_client_cleanup(cli);
            return -1;
        }
    }
    (void)esp_http_client_fetch_headers(cli);
    int status = esp_http_client_get_status_code(cli);
    if (resp_buf != NULL && resp_sz > 1) {
        int rd = esp_http_client_read_response(cli, resp_buf, (int)(resp_sz - 1));
        if (rd > 0) {
            resp_buf[rd] = '\0';
        }
    }
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    return status;
}

static char s_http_resp[2048];

TEST_CASE("ota_service SoftAP e HTTP reais via loopback (OTA, PIN lock e logs)", "[ota_service][wifi][hw]")
{
    ota_service_stop_log_session();
    ota_service_stop_ota();
    ota_service_set_ops(NULL);
    wifi_service_set_ops(NULL);
    system_hal_set_provider(NULL);

    ota_status_t st;

    /* 1. Sessao OTA real */
    TEST_ASSERT_TRUE(ota_service_start_ota());
    TEST_ASSERT_TRUE(wifi_service_is_softap_active());
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_READY, st.state);
    TEST_ASSERT_EQUAL_UINT32(OTA_PIN_LEN, (uint32_t)strlen(st.creds.pin));

    TEST_ASSERT_EQUAL_INT(200, local_http_call(HTTP_METHOD_GET, "/status", NULL, NULL, 0,
                                               s_http_resp, sizeof(s_http_resp)));
    TEST_ASSERT_NOT_NULL(strstr(s_http_resp, "\"ready\""));

    TEST_ASSERT_EQUAL_INT(200, local_http_call(HTTP_METHOD_GET, "/", NULL, NULL, 0,
                                               s_http_resp, sizeof(s_http_resp)));
    TEST_ASSERT_NOT_NULL(strstr(s_http_resp, "html"));

    /* Payload menor que OTA_IMG_HEADER_MIN_LEN (288 B): rejeita 400 e mantem READY */
    static uint8_t s_short_bin[64];
    memset(s_short_bin, 0x00, sizeof(s_short_bin));
    TEST_ASSERT_EQUAL_INT(400, local_http_call(HTTP_METHOD_POST, "/ota", st.creds.pin,
                                               s_short_bin, sizeof(s_short_bin),
                                               s_http_resp, sizeof(s_http_resp)));
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_READY, st.state);

    /* Header com >= 288 B e magic invalido: rejeita 400 -> OTA_STATE_ERROR sem gravar flash */
    static uint8_t s_bad_bin[OTA_IMG_HEADER_MIN_LEN];
    memset(s_bad_bin, 0x00, sizeof(s_bad_bin));
    TEST_ASSERT_EQUAL_INT(400, local_http_call(HTTP_METHOD_POST, "/ota", st.creds.pin,
                                               s_bad_bin, sizeof(s_bad_bin),
                                               s_http_resp, sizeof(s_http_resp)));
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_ERROR, st.state);

    /* Reinicia sessao OTA para validar lockout de 5 PINs errados sem deadlock no httpd */
    ota_service_stop_ota();
    TEST_ASSERT_TRUE(ota_service_start_ota());
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_READY, st.state);

    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(401, local_http_call(HTTP_METHOD_POST, "/ota", "000000",
                                                   NULL, 0, s_http_resp, sizeof(s_http_resp)));
    }
    TEST_ASSERT_EQUAL_INT(423, local_http_call(HTTP_METHOD_POST, "/ota", "999999",
                                               NULL, 0, s_http_resp, sizeof(s_http_resp)));
    vTaskDelay(pdMS_TO_TICKS(50));
    ota_service_tick((uint32_t)(esp_timer_get_time() / 1000LL));
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_LOCKED, st.state);
    TEST_ASSERT_FALSE(wifi_service_is_active());
    ota_service_stop_ota();

    /* 2. Sessao real de Logs Wi-Fi */
    TEST_ASSERT_TRUE(ota_service_start_log_session());
    ota_service_get_status(&st);
    TEST_ASSERT_EQUAL(OTA_STATE_LOG_ACTIVE, st.state);

    TEST_ASSERT_EQUAL_INT(401, local_http_call(HTTP_METHOD_GET, "/logs?since=0", "000000",
                                               NULL, 0, s_http_resp, sizeof(s_http_resp)));

    /* Drena logs de boot do SoftAP e avanca cursor */
    TEST_ASSERT_EQUAL_INT(200, local_http_call(HTTP_METHOD_GET, "/logs?since=0", st.creds.pin,
                                               NULL, 0, s_http_resp, sizeof(s_http_resp)));
    size_t drained = strlen(s_http_resp);

    ESP_LOGI("ota_test", "WIFI_LOG_MARKER_42");
    vTaskDelay(pdMS_TO_TICKS(40));

    char log_path[48];
    snprintf(log_path, sizeof(log_path), "/logs?since=%u", (unsigned)drained);
    TEST_ASSERT_EQUAL_INT(200, local_http_call(HTTP_METHOD_GET, log_path, st.creds.pin,
                                               NULL, 0, s_http_resp, sizeof(s_http_resp)));
    TEST_ASSERT_NOT_NULL(strstr(s_http_resp, "WIFI_LOG_MARKER_42"));

    TEST_ASSERT_EQUAL_INT(200, local_http_call(HTTP_METHOD_POST, "/logs/stop", st.creds.pin,
                                               NULL, 0, s_http_resp, sizeof(s_http_resp)));
    vTaskDelay(pdMS_TO_TICKS(50));
    ota_service_tick((uint32_t)(esp_timer_get_time() / 1000LL));
    TEST_ASSERT_FALSE(ota_service_is_log_active());
    TEST_ASSERT_FALSE(wifi_service_is_active());

    ota_service_stop_log_session();
    ota_service_stop_ota();
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());
}
#endif

TEST_CASE("ota_service suporta senha persistente por placa e sessao SD logs", "[ota_service]")
{
    uint8_t mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0x12, 0x34};
    ota_session_creds_t c1, c2;

    TEST_ASSERT_TRUE(ota_service_generate_session_credentials(mac, "FIXA9876", mock_rng, &c1));
    TEST_ASSERT_EQUAL_STRING("ESP32-OTA-1234", c1.ssid);
    TEST_ASSERT_EQUAL_STRING("FIXA9876", c1.password);
    TEST_ASSERT_EQUAL_UINT32(OTA_PIN_LEN, (uint32_t)strlen(c1.pin));

    /* Senha invalida (< 8) gera uma aleatoria */
    TEST_ASSERT_TRUE(ota_service_generate_session_credentials(mac, "1234", mock_rng, &c2));
    TEST_ASSERT_EQUAL_UINT32(OTA_WPA2_PASS_LEN, (uint32_t)strlen(c2.password));

    /* Timeout vale tambem para SD_LOGS_ACTIVE */
    TEST_ASSERT_TRUE(ota_service_is_session_expired(OTA_INACTIVITY_TIMEOUT_MS, 0U,
                                                    OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_SD_LOGS_ACTIVE));
    TEST_ASSERT_FALSE(ota_service_is_session_expired(OTA_INACTIVITY_TIMEOUT_MS - 1U, 0U,
                                                     OTA_INACTIVITY_TIMEOUT_MS, OTA_STATE_SD_LOGS_ACTIVE));

    /* Rotacao de senha */
    char rotated[16] = {0};
    TEST_ASSERT_TRUE(ota_service_rotate_softap_password(rotated, sizeof(rotated)));
    TEST_ASSERT_EQUAL_UINT32(OTA_WPA2_PASS_LEN, (uint32_t)strlen(rotated));
}
