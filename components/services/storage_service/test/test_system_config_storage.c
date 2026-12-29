#include "unity.h"
#include "system_config_storage.h"

TEST_CASE("system_config valida rotacao 0, 90, 180 ou 270", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(0));
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(90));
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(180));
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(270));
    TEST_ASSERT_FALSE(system_config_is_valid_rotation(45));
    TEST_ASSERT_FALSE(system_config_is_valid_rotation(135));
    TEST_ASSERT_FALSE(system_config_is_valid_rotation(360));
    TEST_ASSERT_FALSE(system_config_save_rotation(45));
}

TEST_CASE("system_config faz clamp de brilho entre 1 e 100", "[storage_service]")
{
    TEST_ASSERT_EQUAL_UINT8(1, system_config_clamp_brightness(0));
    TEST_ASSERT_EQUAL_UINT8(1, system_config_clamp_brightness(-50));
    TEST_ASSERT_EQUAL_UINT8(55, system_config_clamp_brightness(55));
    TEST_ASSERT_EQUAL_UINT8(100, system_config_clamp_brightness(150));
}

TEST_CASE("system_config persiste rotacao e brilho", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_save_rotation(0));
    TEST_ASSERT_EQUAL_UINT16(0, system_config_load_rotation(90));
    TEST_ASSERT_TRUE(system_config_save_rotation(180));
    TEST_ASSERT_EQUAL_UINT16(180, system_config_load_rotation(90));
    TEST_ASSERT_TRUE(system_config_save_rotation(270));
    TEST_ASSERT_EQUAL_UINT16(270, system_config_load_rotation(90));
    TEST_ASSERT_TRUE(system_config_save_rotation(90));
    TEST_ASSERT_EQUAL_UINT16(90, system_config_load_rotation(270));

    TEST_ASSERT_TRUE(system_config_save_brightness(73));
    TEST_ASSERT_EQUAL_UINT8(73, system_config_load_brightness(50));
}

TEST_CASE("system_config persiste timeout, pre_dim, sleep e opcoes da status bar", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(0));
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(15));
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(30));
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(60));
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(120));
    TEST_ASSERT_TRUE(system_config_is_valid_screen_timeout_s(300));
    TEST_ASSERT_FALSE(system_config_is_valid_screen_timeout_s(10));
    TEST_ASSERT_FALSE(system_config_is_valid_screen_timeout_s(45));
    TEST_ASSERT_FALSE(system_config_is_valid_screen_timeout_s(600));
    TEST_ASSERT_FALSE(system_config_save_screen_timeout_s(45));

    TEST_ASSERT_TRUE(system_config_save_screen_timeout_s(60));
    TEST_ASSERT_EQUAL_UINT16(60, system_config_load_screen_timeout_s(30));
    TEST_ASSERT_TRUE(system_config_save_screen_timeout_s(0));
    TEST_ASSERT_EQUAL_UINT16(0, system_config_load_screen_timeout_s(30));
    TEST_ASSERT_TRUE(system_config_save_screen_timeout_s(30));

    TEST_ASSERT_TRUE(system_config_save_pre_dim(false));
    TEST_ASSERT_FALSE(system_config_load_pre_dim(true));
    TEST_ASSERT_TRUE(system_config_save_pre_dim(true));
    TEST_ASSERT_TRUE(system_config_load_pre_dim(false));

    TEST_ASSERT_TRUE(system_config_is_valid_sleep_mode(0));
    TEST_ASSERT_TRUE(system_config_is_valid_sleep_mode(1));
    TEST_ASSERT_TRUE(system_config_is_valid_sleep_mode(2));
    TEST_ASSERT_FALSE(system_config_is_valid_sleep_mode(3));
    TEST_ASSERT_FALSE(system_config_is_valid_sleep_mode(255));
    TEST_ASSERT_FALSE(system_config_save_sleep_mode(3));

    TEST_ASSERT_TRUE(system_config_save_sleep_mode(1));
    TEST_ASSERT_EQUAL_UINT8(1, system_config_load_sleep_mode(0));
    TEST_ASSERT_TRUE(system_config_save_sleep_mode(2));
    TEST_ASSERT_EQUAL_UINT8(2, system_config_load_sleep_mode(0));
    TEST_ASSERT_TRUE(system_config_save_sleep_mode(0));

    TEST_ASSERT_TRUE(system_config_save_status_bat_pct(false));
    TEST_ASSERT_FALSE(system_config_load_status_bat_pct(true));
    TEST_ASSERT_TRUE(system_config_save_status_bat_pct(true));

    TEST_ASSERT_TRUE(system_config_save_status_hide_inactive(true));
    TEST_ASSERT_TRUE(system_config_load_status_hide_inactive(false));
    TEST_ASSERT_TRUE(system_config_save_status_hide_inactive(false));
}

TEST_CASE("system_config persiste auto_rotation", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_save_auto_rotation(false));
    TEST_ASSERT_FALSE(system_config_load_auto_rotation(true));
    TEST_ASSERT_TRUE(system_config_save_auto_rotation(true));
    TEST_ASSERT_TRUE(system_config_load_auto_rotation(false));
    TEST_ASSERT_TRUE(system_config_save_auto_rotation(false));
    TEST_ASSERT_FALSE(system_config_load_auto_rotation(true));
}

TEST_CASE("system_config persiste auto-reconnect HID", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_save_hid_auto_reconnect(true));
    TEST_ASSERT_TRUE(system_config_load_hid_auto_reconnect(false));
    TEST_ASSERT_TRUE(system_config_save_hid_auto_reconnect(false));
    TEST_ASSERT_FALSE(system_config_load_hid_auto_reconnect(true));
}

TEST_CASE("system_config persiste phone_sync_boot", "[storage_service]")
{
    TEST_ASSERT_FALSE(system_config_load_phone_sync_boot(false));
    TEST_ASSERT_TRUE(system_config_save_phone_sync_boot(true));
    TEST_ASSERT_TRUE(system_config_load_phone_sync_boot(false));
    TEST_ASSERT_TRUE(system_config_save_phone_sync_boot(false));
    TEST_ASSERT_FALSE(system_config_load_phone_sync_boot(true));
}

TEST_CASE("system_config gerencia lista HID pareados com limite e fronteiras", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_clear_paired_hids());

    system_paired_hid_t list[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
    TEST_ASSERT_EQUAL_INT(0, system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS));
    TEST_ASSERT_EQUAL_INT(0, system_config_load_paired_hids(NULL, 4));
    TEST_ASSERT_EQUAL_INT(0, system_config_load_paired_hids(list, 0));
    TEST_ASSERT_FALSE(system_config_upsert_paired_hid(NULL));
    TEST_ASSERT_FALSE(system_config_remove_paired_hid(NULL));

    system_paired_hid_t zero = {0};
    TEST_ASSERT_FALSE(system_config_upsert_paired_hid(&zero));

    /* Preenche ate o limite */
    for (uint8_t i = 0; i < SYSTEM_CONFIG_MAX_PAIRED_HIDS; i++) {
        system_paired_hid_t h = {
            .mac = {0xAA, 0xBB, 0xCC, 0x00, 0x00, (uint8_t)(i + 1)},
            .addr_type = 0,
            .hid_type = 1,
            .name = "HID",
        };
        TEST_ASSERT_TRUE(system_config_upsert_paired_hid(&h));
    }
    TEST_ASSERT_EQUAL_INT(SYSTEM_CONFIG_MAX_PAIRED_HIDS,
                          system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS));

    /* Upsert de MAC existente nao aumenta contagem */
    system_paired_hid_t updated = {
        .mac = {0xAA, 0xBB, 0xCC, 0x00, 0x00, 2},
        .addr_type = 1,
        .hid_type = 2,
        .name = "Mouse Atualizado",
    };
    TEST_ASSERT_TRUE(system_config_upsert_paired_hid(&updated));
    TEST_ASSERT_EQUAL_INT(SYSTEM_CONFIG_MAX_PAIRED_HIDS,
                          system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS));
    TEST_ASSERT_EQUAL_UINT8(2, list[1].hid_type);

    /* N+1 remove o mais antigo (mac final 1) */
    system_paired_hid_t fifth = {
        .mac = {0xAA, 0xBB, 0xCC, 0x00, 0x00, 9},
        .addr_type = 0,
        .hid_type = 3,
        .name = "Gamepad 5",
    };
    TEST_ASSERT_TRUE(system_config_upsert_paired_hid(&fifth));
    TEST_ASSERT_EQUAL_INT(SYSTEM_CONFIG_MAX_PAIRED_HIDS,
                          system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS));
    TEST_ASSERT_EQUAL_UINT8(2, list[0].mac[5]);
    TEST_ASSERT_EQUAL_UINT8(9, list[SYSTEM_CONFIG_MAX_PAIRED_HIDS - 1].mac[5]);

    /* Remocao existente e inexistente */
    uint8_t mac2[6] = {0xAA, 0xBB, 0xCC, 0x00, 0x00, 2};
    uint8_t mac_miss[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    TEST_ASSERT_TRUE(system_config_remove_paired_hid(mac2));
    TEST_ASSERT_FALSE(system_config_remove_paired_hid(mac_miss));
    TEST_ASSERT_EQUAL_INT(SYSTEM_CONFIG_MAX_PAIRED_HIDS - 1,
                          system_config_load_paired_hids(list, SYSTEM_CONFIG_MAX_PAIRED_HIDS));

    TEST_ASSERT_TRUE(system_config_clear_paired_hids());
}

TEST_CASE("system_config gerencia redes Wi-Fi com limite de 4, upsert e fronteiras", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_clear_wifi_networks());

    system_wifi_network_t list[SYSTEM_CONFIG_MAX_WIFI_NETWORKS];
    TEST_ASSERT_EQUAL_INT(0, system_config_load_wifi_networks(list, SYSTEM_CONFIG_MAX_WIFI_NETWORKS));
    TEST_ASSERT_EQUAL_INT(0, system_config_load_wifi_networks(NULL, 4));
    TEST_ASSERT_EQUAL_INT(0, system_config_load_wifi_networks(list, 0));

    /* Fronteiras invalidas */
    TEST_ASSERT_FALSE(system_config_upsert_wifi_network(NULL, "12345678"));
    TEST_ASSERT_FALSE(system_config_upsert_wifi_network("", "12345678"));
    TEST_ASSERT_FALSE(system_config_upsert_wifi_network("123456789012345678901234567890123", "12345678")); /* 33 */
    TEST_ASSERT_FALSE(system_config_upsert_wifi_network(
        "Rede",
        "1234567890123456789012345678901234567890123456789012345678901234")); /* 64 */
    TEST_ASSERT_FALSE(system_config_remove_wifi_network(NULL));
    TEST_ASSERT_FALSE(system_config_remove_wifi_network(""));

    /* Preenche 4 redes (incluindo aberta com NULL) */
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net1", "pass1"));
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net2", "pass2"));
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net3", NULL));
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net4", "pass4"));
    TEST_ASSERT_EQUAL_INT(4, system_config_load_wifi_networks(list, 4));
    TEST_ASSERT_EQUAL_STRING("", list[2].password);

    /* Upsert de SSID existente atualiza senha sem aumentar contagem */
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net2", "nova_senha"));
    TEST_ASSERT_EQUAL_INT(4, system_config_load_wifi_networks(list, 4));
    TEST_ASSERT_EQUAL_STRING("nova_senha", list[1].password);

    /* 5a rede remove a mais antiga (Net1) */
    TEST_ASSERT_TRUE(system_config_upsert_wifi_network("Net5", "pass5"));
    TEST_ASSERT_EQUAL_INT(4, system_config_load_wifi_networks(list, 4));
    TEST_ASSERT_EQUAL_STRING("Net2", list[0].ssid);
    TEST_ASSERT_EQUAL_STRING("Net5", list[3].ssid);

    TEST_ASSERT_TRUE(system_config_remove_wifi_network("Net3"));
    TEST_ASSERT_FALSE(system_config_remove_wifi_network("Inexistente"));
    TEST_ASSERT_EQUAL_INT(3, system_config_load_wifi_networks(list, 4));

    TEST_ASSERT_TRUE(system_config_clear_wifi_networks());
}
