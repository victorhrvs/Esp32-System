#include <string.h>
#include "unity.h"
#include "wifi_service.h"

static int s_wifi_inits = 0;
static int s_wifi_deinits = 0;
static int s_ap_starts = 0;
static int s_ap_stops = 0;
static char s_last_ap_ssid[36] = {0};
static char s_last_ap_pass[68] = {0};

static void reset_wifi_mocks(void)
{
    s_wifi_inits = 0;
    s_wifi_deinits = 0;
    s_ap_starts = 0;
    s_ap_stops = 0;
    memset(s_last_ap_ssid, 0, sizeof(s_last_ap_ssid));
    memset(s_last_ap_pass, 0, sizeof(s_last_ap_pass));
}

static bool mock_init(void) { s_wifi_inits++; return true; }
static void mock_deinit(void) { s_wifi_deinits++; }
static bool mock_connect(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
    return true;
}
static void mock_disconnect(void) {}
static bool mock_start_ap(const char *ssid, const char *password)
{
    s_ap_starts++;
    strncpy(s_last_ap_ssid, ssid, sizeof(s_last_ap_ssid) - 1);
    strncpy(s_last_ap_pass, password, sizeof(s_last_ap_pass) - 1);
    return true;
}
static void mock_stop_ap(void) { s_ap_stops++; }
static bool mock_get_mac(uint8_t out_mac[6])
{
    out_mac[0] = 0xAA; out_mac[1] = 0xBB; out_mac[2] = 0xCC;
    out_mac[3] = 0xDD; out_mac[4] = 0xE1; out_mac[5] = 0x40;
    return true;
}

TEST_CASE("wifi_service gerencia lifecycle via refcount", "[wifi]")
{
    reset_wifi_mocks();

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect,
        .disconnect_sta = mock_disconnect,
    };
    wifi_service_set_ops(&ops);

    TEST_ASSERT_FALSE(wifi_service_is_active());
    TEST_ASSERT_FALSE(wifi_service_connect("Rede", "Senha"));

    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_EQUAL_INT(1, s_wifi_inits);
    TEST_ASSERT_TRUE(wifi_service_connect("Rede", "Senha"));

    wifi_service_release();
    TEST_ASSERT_EQUAL_INT(0, s_wifi_deinits);
    wifi_service_release();
    TEST_ASSERT_EQUAL_INT(1, s_wifi_deinits);
    TEST_ASSERT_FALSE(wifi_service_is_active());

    /* release extra em refcount 0 nao pode subflow nem chamar deinit */
    wifi_service_release();
    TEST_ASSERT_EQUAL_INT(0, wifi_service_get_refcount());
    TEST_ASSERT_EQUAL_INT(1, s_wifi_deinits);

    wifi_service_set_ops(NULL);
}

TEST_CASE("wifi_service valida SoftAP WPA2 e limpa estado no release", "[wifi]")
{
    reset_wifi_mocks();

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect,
        .disconnect_sta = mock_disconnect,
        .start_softap = mock_start_ap,
        .stop_softap = mock_stop_ap,
        .get_mac = mock_get_mac,
    };
    wifi_service_set_ops(&ops);

    /* Nao pode subir SoftAP sem acquire() */
    TEST_ASSERT_FALSE(wifi_service_start_softap("ESP32-OTA-E140", "ABCD2345"));
    TEST_ASSERT_EQUAL_INT(0, s_ap_starts);
    TEST_ASSERT_FALSE(wifi_service_get_mac(NULL));

    TEST_ASSERT_TRUE(wifi_service_acquire());

    /* Fronteiras de SSID e senha WPA2 */
    TEST_ASSERT_FALSE(wifi_service_start_softap(NULL, "ABCD2345"));
    TEST_ASSERT_FALSE(wifi_service_start_softap("", "ABCD2345"));
    TEST_ASSERT_FALSE(wifi_service_start_softap("ESP32-OTA-E140", NULL));
    TEST_ASSERT_FALSE(wifi_service_start_softap("ESP32-OTA-E140", "1234567")); /* 7 chars */
    TEST_ASSERT_FALSE(wifi_service_start_softap("ESP32-OTA-E140",
        "1234567890123456789012345678901234567890123456789012345678901234")); /* 64 chars */
    TEST_ASSERT_FALSE(wifi_service_start_softap("123456789012345678901234567890123", "ABCD2345")); /* 33 chars */
    TEST_ASSERT_EQUAL_INT(0, s_ap_starts);

    /* Senha valida com exatamente 8 chars */
    TEST_ASSERT_TRUE(wifi_service_start_softap("ESP32-OTA-E140", "ABCD2345"));
    TEST_ASSERT_TRUE(wifi_service_is_softap_active());
    TEST_ASSERT_EQUAL_INT(1, s_ap_starts);
    TEST_ASSERT_EQUAL_STRING("ESP32-OTA-E140", s_last_ap_ssid);

    uint8_t mac[6] = {0};
    TEST_ASSERT_TRUE(wifi_service_get_mac(mac));
    TEST_ASSERT_EQUAL_HEX8(0xE1, mac[4]);
    TEST_ASSERT_EQUAL_HEX8(0x40, mac[5]);

    wifi_service_stop_softap();
    TEST_ASSERT_FALSE(wifi_service_is_softap_active());
    TEST_ASSERT_EQUAL_INT(1, s_ap_stops);

    /* Release final tambem limpa is_softap_active mesmo sem stop explicito */
    TEST_ASSERT_TRUE(wifi_service_start_softap("ESP32-OTA-E140", "WXYZ6789"));
    TEST_ASSERT_TRUE(wifi_service_is_softap_active());
    wifi_service_release();
    TEST_ASSERT_FALSE(wifi_service_is_softap_active());
    TEST_ASSERT_FALSE(wifi_service_is_active());

    wifi_service_set_ops(NULL);
}

static int s_time_sync_hits = 0;
static void on_test_time_sync(void) { s_time_sync_hits++; }

TEST_CASE("wifi_service bloqueia STA com SoftAP ativo e coordena sync de hora", "[wifi]")
{
    reset_wifi_mocks();
    s_time_sync_hits = 0;
    wifi_service_reset_for_test();

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect,
        .disconnect_sta = mock_disconnect,
        .start_softap = mock_start_ap,
        .stop_softap = mock_stop_ap,
        .get_mac = mock_get_mac,
    };
    wifi_service_set_ops(&ops);
    wifi_service_register_time_sync_cb(on_test_time_sync);

    TEST_ASSERT_FALSE(wifi_service_is_ble_time_synced());
    TEST_ASSERT_FALSE(wifi_service_is_time_synced());
    wifi_service_notify_ble_time_synced();
    TEST_ASSERT_TRUE(wifi_service_is_ble_time_synced());
    TEST_ASSERT_TRUE(wifi_service_is_time_synced());
    TEST_ASSERT_EQUAL_INT(1, s_time_sync_hits);

    wifi_service_unregister_time_sync_cb(on_test_time_sync);
    wifi_service_notify_ble_time_synced();
    TEST_ASSERT_EQUAL_INT(1, s_time_sync_hits);

    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_TRUE(wifi_service_start_softap("ESP32-OTA-E140", "ABCD2345"));
    TEST_ASSERT_FALSE(wifi_service_connect("Rede", "Senha"));
    TEST_ASSERT_FALSE(wifi_service_connect_known_networks(500));
    wifi_service_stop_softap();
    wifi_service_release();

    wifi_service_reset_for_test();
}

#include "system_config_storage.h"

static int s_scan_hits = 0;
static int s_disc_hits = 0;
static int s_tried_count = 0;
static char s_tried_ssids[4][33];

static int mock_scan_aps(wifi_scan_ap_t *out_list, int max_items)
{
    s_scan_hits++;
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    snprintf(out_list[0].ssid, sizeof(out_list[0].ssid), "Lab_AP");
    out_list[0].rssi = -42;
    out_list[0].is_open = false;
    return 1;
}

static bool mock_connect_record(const char *ssid, const char *password)
{
    (void)password;
    if (s_tried_count < 4) {
        snprintf(s_tried_ssids[s_tried_count], sizeof(s_tried_ssids[0]), "%s", ssid);
        s_tried_count++;
    }
    /* Falha na primeira rede NVS para provar ordem NVS_Net_1 -> NVS_Net_2 */
    return (strcmp(ssid, "NVS_Net_2") == 0);
}

static void mock_disconnect_record(void)
{
    s_disc_hits++;
}

TEST_CASE("wifi_service faz scan, teste de conexao e prioriza redes NVS", "[wifi]")
{
    reset_wifi_mocks();
    s_scan_hits = 0;
    s_disc_hits = 0;
    s_tried_count = 0;
    memset(s_tried_ssids, 0, sizeof(s_tried_ssids));
    wifi_service_reset_for_test();
    TEST_ASSERT_TRUE(system_config_clear_wifi_networks());

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect_record,
        .disconnect_sta = mock_disconnect_record,
        .start_softap = mock_start_ap,
        .stop_softap = mock_stop_ap,
        .scan_aps = mock_scan_aps,
    };
    wifi_service_set_ops(&ops);

    wifi_scan_ap_t aps[4];
    /* Sem acquire -> 0 */
    TEST_ASSERT_EQUAL_INT(0, wifi_service_scan(aps, 4));
    TEST_ASSERT_FALSE(wifi_service_test_connect("NVS_Net_2", "pw", 500));

    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_EQUAL_INT(0, wifi_service_scan(NULL, 4));
    TEST_ASSERT_EQUAL_INT(0, wifi_service_scan(aps, 0));

    /* Com SoftAP ativo -> scan bloqueado */
    TEST_ASSERT_TRUE(wifi_service_start_softap("ESP32-OTA-E140", "ABCD2345"));
    TEST_ASSERT_EQUAL_INT(0, wifi_service_scan(aps, 4));
    wifi_service_stop_softap();

    /* Scan valido */
    TEST_ASSERT_EQUAL_INT(1, wifi_service_scan(aps, 4));
    TEST_ASSERT_EQUAL_INT(1, s_scan_hits);
    TEST_ASSERT_EQUAL_STRING("Lab_AP", aps[0].ssid);

    /* Prioridade NVS: tenta NVS_Net_1 depois NVS_Net_2 */
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("NVS_Net_1", "pw1"));
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("NVS_Net_2", "pw2"));
    TEST_ASSERT_TRUE(wifi_service_connect_known_networks(500));
    TEST_ASSERT_EQUAL_INT(2, s_tried_count);
    TEST_ASSERT_EQUAL_STRING("NVS_Net_1", s_tried_ssids[0]);
    TEST_ASSERT_EQUAL_STRING("NVS_Net_2", s_tried_ssids[1]);

    /* test_connect sempre desconecta ao terminar */
    TEST_ASSERT_TRUE(wifi_service_test_connect("NVS_Net_2", "pw2", 500));
    TEST_ASSERT_EQUAL_INT(1, s_disc_hits);
    TEST_ASSERT_FALSE(wifi_service_test_connect("NVS_Net_1", "pw1", 500));
    TEST_ASSERT_EQUAL_INT(2, s_disc_hits);

    wifi_service_release();
    TEST_ASSERT_TRUE(system_config_clear_wifi_networks());
    wifi_service_reset_for_test();
}

TEST_CASE("wifi_service_request_sntp_sync_now dispara sync e bloqueia com SoftAP", "[wifi]")
{
    reset_wifi_mocks();
    s_time_sync_hits = 0;
    wifi_service_reset_for_test();

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect,
        .disconnect_sta = mock_disconnect,
        .start_softap = mock_start_ap,
        .stop_softap = mock_stop_ap,
    };
    wifi_service_set_ops(&ops);
    wifi_service_register_time_sync_cb(on_test_time_sync);

    /* Bloqueado enquanto SoftAP ativo */
    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_TRUE(wifi_service_start_softap("ESP32-OTA-E140", "ABCD2345"));
    TEST_ASSERT_FALSE(wifi_service_request_sntp_sync_now());
    TEST_ASSERT_EQUAL_INT(0, s_time_sync_hits);
    TEST_ASSERT_FALSE(wifi_service_is_time_synced());
    wifi_service_stop_softap();
    wifi_service_release();

    /* Sucesso fora de SoftAP */
    TEST_ASSERT_TRUE(wifi_service_request_sntp_sync_now());
    TEST_ASSERT_TRUE(wifi_service_is_time_synced());
    TEST_ASSERT_EQUAL_INT(1, s_time_sync_hits);

    wifi_service_reset_for_test();
}
