#include <math.h>
#include <string.h>
#include "unity.h"
#include "phone_sync.h"
#include "ble_service.h"
#include "system_config_storage.h"
#include "wifi_service.h"

static void reset_all(void)
{
    phone_sync_reset_for_test();
    ble_service_reset_for_test();
    wifi_service_reset_for_test();
    (void)system_config_save_phone_sync_boot(false);
}

TEST_CASE("phone_sync calcula velocidade Haversine, jitter e fronteiras GPS", "[phone_sync]")
{
    reset_all();
    float spd = -1.0f;

    TEST_ASSERT_EQUAL(PHONE_GPS_DISCONNECTED, phone_sync_get_gps_status(1000));
    TEST_ASSERT_FALSE(phone_sync_get_speed(1000, &spd));

    phone_sync_on_connection_changed(true);
    TEST_ASSERT_EQUAL(PHONE_GPS_CONNECTED_NO_FIX, phone_sync_get_gps_status(1000));

    /* Coordenadas invalidas ou (0,0) sao ignoradas */
    phone_sync_on_gps_payload("0.0,0.0,50.0,5.0", 1000);
    phone_sync_on_gps_payload("95.0,-46.6,50.0,5.0", 1000);
    phone_sync_on_gps_payload("-23.5,190.0,50.0,5.0", 1000);
    TEST_ASSERT_EQUAL(PHONE_GPS_CONNECTED_NO_FIX, phone_sync_get_gps_status(1000));

    /* 4 campos com velocidade explicita */
    phone_sync_on_gps_payload("-23.5505,-46.6333,72.5,5.0", 2000);
    TEST_ASSERT_EQUAL(PHONE_GPS_VALID, phone_sync_get_gps_status(2500));
    TEST_ASSERT_TRUE(phone_sync_get_speed(2500, &spd));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 72.5f, spd);

    /* Timeout de 12s derruba validade mas mantem conectado */
    TEST_ASSERT_EQUAL(PHONE_GPS_CONNECTED_NO_FIX, phone_sync_get_gps_status(14001));
    TEST_ASSERT_FALSE(phone_sync_get_speed(14001, &spd));

    /* Reinicia para testar Haversine puro (2 campos) */
    phone_sync_on_connection_changed(false);
    TEST_ASSERT_EQUAL(PHONE_GPS_DISCONNECTED, phone_sync_get_gps_status(15000));

    /* ~11.12m em 1s => ~40 km/h */
    phone_sync_on_gps_payload("-23.55050,-46.63330", 20000);
    TEST_ASSERT_EQUAL(PHONE_GPS_CONNECTED_NO_FIX, phone_sync_get_gps_status(20000)); /* 1a amostra sem delta */

    /* dt < 200 ms deve ser ignorado */
    phone_sync_on_gps_payload("-23.55040,-46.63330", 20100);
    TEST_ASSERT_FALSE(phone_sync_get_speed(20100, &spd));

    /* dt = 1000 ms, delta lat = +0.0001 deg (~11.12 m) => ~40 km/h */
    phone_sync_on_gps_payload("-23.55040,-46.63330", 21000);
    TEST_ASSERT_TRUE(phone_sync_get_speed(21000, &spd));
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 40.0f, spd);

    /* Jitter (< 1.5m && < 2.5 km/h) deve zerar velocidade */
    phone_sync_on_gps_payload("-23.550405,-46.63330", 25000);
    TEST_ASSERT_TRUE(phone_sync_get_speed(25000, &spd));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, spd);

    /* Outlier > 300 km/h deve ser rejeitado */
    phone_sync_on_gps_payload("-23.50000,-46.63330", 26000);
    TEST_ASSERT_TRUE(phone_sync_get_speed(26000, &spd));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, spd);

    /* Gap > 15s reseta amostra de velocidade */
    phone_sync_on_gps_payload("-23.50010,-46.63330", 42000);
    TEST_ASSERT_FALSE(phone_sync_get_speed(42000, &spd));

    /* Desconexao limpa coordenadas */
    phone_sync_on_connection_changed(false);
    char lat[32] = {0}, lon[32] = {0};
    TEST_ASSERT_FALSE(phone_sync_get_coords(lat, sizeof(lat), lon, sizeof(lon)));
    TEST_ASSERT_EQUAL(PHONE_GPS_DISCONNECTED, phone_sync_get_gps_status(42500));

    reset_all();
}

TEST_CASE("phone_sync gerencia refcount, boot toggle e time sync", "[phone_sync]")
{
    reset_all();

    /* Default boot OFF nao liga BLE */
    TEST_ASSERT_FALSE(phone_sync_boot_init());
    TEST_ASSERT_FALSE(phone_sync_is_active());
    TEST_ASSERT_FALSE(ble_service_is_active());

    /* Acquire / Release sob demanda */
    TEST_ASSERT_TRUE(phone_sync_acquire());
    TEST_ASSERT_TRUE(phone_sync_acquire());
    TEST_ASSERT_EQUAL_INT(2, phone_sync_get_refcount());
    TEST_ASSERT_TRUE(phone_sync_is_active());
    TEST_ASSERT_TRUE(ble_service_is_active());

    phone_sync_release();
    TEST_ASSERT_TRUE(phone_sync_is_active());
    phone_sync_release();
    TEST_ASSERT_FALSE(phone_sync_is_active());
    TEST_ASSERT_FALSE(ble_service_is_active());

    /* Boot toggle persistente */
    TEST_ASSERT_TRUE(phone_sync_set_boot_enabled(true));
    TEST_ASSERT_TRUE(phone_sync_get_boot_enabled());
    TEST_ASSERT_TRUE(phone_sync_is_active());
    TEST_ASSERT_TRUE(ble_service_is_active());

    TEST_ASSERT_TRUE(phone_sync_set_boot_enabled(false));
    TEST_ASSERT_FALSE(phone_sync_is_active());
    TEST_ASSERT_FALSE(ble_service_is_active());

    /* Time sync notifica wifi_service */
    TEST_ASSERT_FALSE(wifi_service_is_ble_time_synced());
    phone_sync_on_time_sync(1735264512U);
    TEST_ASSERT_TRUE(wifi_service_is_ble_time_synced());

    reset_all();
}

TEST_CASE("phone_sync parses optional R-19 speed limit and radar distance", "[phone_sync]")
{
    reset_all();
    phone_sync_on_connection_changed(true);

    uint16_t limit = 99;
    uint16_t radar_dist = 99;
    float spd = 0.0f;

    /* 6 campos OSM (sem radar) */
    phone_sync_on_gps_payload("-15.793900,-47.882800,58.0,5.0,60,0", 1000U);
    TEST_ASSERT_TRUE(phone_sync_get_speed(1500U, &spd));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 58.0f, spd);
    TEST_ASSERT_TRUE(phone_sync_get_speed_limit(1500U, &limit, &radar_dist));
    TEST_ASSERT_EQUAL_UINT16(60, limit);
    TEST_ASSERT_EQUAL_UINT16(0, radar_dist);

    /* 6 campos Radar a frente */
    phone_sync_on_gps_payload("-15.963000,-48.023300,62.0,4.0,40,180", 2000U);
    TEST_ASSERT_TRUE(phone_sync_get_speed_limit(2500U, &limit, &radar_dist));
    TEST_ASSERT_EQUAL_UINT16(40, limit);
    TEST_ASSERT_EQUAL_UINT16(180, radar_dist);

    /* Payload legado de 4 campos limpa limite anterior */
    phone_sync_on_gps_payload("-15.963000,-48.023300,60.0,4.0", 3000U);
    TEST_ASSERT_FALSE(phone_sync_get_speed_limit(3500U, &limit, &radar_dist));
    TEST_ASSERT_EQUAL_UINT16(0, limit);
    TEST_ASSERT_EQUAL_UINT16(0, radar_dist);

    /* Limites invalidos / fora da faixa */
    phone_sync_on_gps_payload("-15.963000,-48.023300,60.0,4.0,250,100", 4000U);
    TEST_ASSERT_FALSE(phone_sync_get_speed_limit(4100U, &limit, &radar_dist));
    phone_sync_on_gps_payload("-15.963000,-48.023300,60.0,4.0,abc,100", 4200U);
    TEST_ASSERT_FALSE(phone_sync_get_speed_limit(4300U, &limit, &radar_dist));

    /* Timeout e desconexao limpam o limite */
    phone_sync_on_gps_payload("-15.963000,-48.023300,60.0,4.0,50,120", 5000U);
    TEST_ASSERT_TRUE(phone_sync_get_speed_limit(5000U + PHONE_GPS_TIMEOUT_MS, &limit, &radar_dist));
    TEST_ASSERT_FALSE(phone_sync_get_speed_limit(5000U + PHONE_GPS_TIMEOUT_MS + 1U, &limit, &radar_dist));
    TEST_ASSERT_EQUAL_UINT16(0, limit);

    phone_sync_on_gps_payload("-15.963000,-48.023300,60.0,4.0,50,120", 6000U);
    phone_sync_on_connection_changed(false);
    TEST_ASSERT_FALSE(phone_sync_get_speed_limit(6100U, &limit, &radar_dist));

    reset_all();
}

TEST_CASE("phone_sync formata e publica sessao Wi-Fi (PIN) em 0xFF55", "[phone_sync]")
{
    reset_all();
    char buf[64];
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)phone_sync_format_wifi_session_payload("OTA", "S", "1", NULL, 0U));
    TEST_ASSERT_EQUAL_UINT32(4U, (uint32_t)phone_sync_format_wifi_session_payload(NULL, "ESP32-OTA-1234", "123456", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("IDLE", buf);
    TEST_ASSERT_EQUAL_UINT32(4U, (uint32_t)phone_sync_format_wifi_session_payload("OTA", "", "123456", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("IDLE", buf);
    TEST_ASSERT_EQUAL_UINT32(4U, (uint32_t)phone_sync_format_wifi_session_payload("OTA", "ESP32-OTA-1234", "", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("IDLE", buf);

    TEST_ASSERT_TRUE(phone_sync_format_wifi_session_payload("SDLOGS", "ESP32-OTA-AB12", "482910", buf, sizeof(buf)) > 0U);
    TEST_ASSERT_EQUAL_STRING("SDLOGS,ESP32-OTA-AB12,482910", buf);

    TEST_ASSERT_TRUE(phone_sync_set_wifi_session("SDLOGS", "ESP32-OTA-AB12", "482910"));
    phone_sync_clear_wifi_session();
    reset_all();
}
