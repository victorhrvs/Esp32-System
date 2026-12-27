#include <math.h>
#include <string.h>
#include "unity.h"
#include "app_obd2.h"
#include "app_manager.h"
#include "obd_reader.h"
#include "obd_logger.h"
#include "obd_storage.h"
#include "efficiency_model.h"
#include "phone_sync.h"
#include "ble_service.h"
#include "wifi_service.h"

static void reset_env(void)
{
    app_manager_reset();
    obd_reader_reset_for_test();
    obd_storage_reset_for_test();
    phone_sync_reset_for_test();
    ble_service_reset_for_test();
    wifi_service_reset_for_test();
}

TEST_CASE("app_obd2 decodifica PIDs ELM327, filtra erros e aplica offset ATRV", "[app_obd2]")
{
    obd_decoded_pid_t d;

    /* Erros ELM327 */
    TEST_ASSERT_TRUE(obd_reader_is_elm_error(""));
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("NODATA"));
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("UNABLETOCONNECT"));
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("BUSINIT:...ERROR"));
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("STOPPED"));
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("?"));
    TEST_ASSERT_FALSE(obd_reader_decode_clean_response("NODATA", 0.0f, &d));

    /* RPM: 41 0C 1A F8 -> (0x1A*256 + 0xF8)/4 = 1726.0 rpm */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("410C1AF8", 0.0f, &d));
    TEST_ASSERT_TRUE(d.valid);
    TEST_ASSERT_EQUAL_HEX8(0x0C, d.pid);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1726.0f, d.value);

    /* Coolant: 41 05 82 -> 130 - 40 = 90 C */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("410582", 0.0f, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 90.0f, d.value);

    /* MAP: 41 0B 32 -> 50 kPa */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("410B32", 0.0f, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, d.value);

    /* IAT: 41 0F 46 -> 70 - 40 = 30 C */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("410F46", 0.0f, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 30.0f, d.value);

    /* SPEED: 41 0D 3C -> 60 km/h */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("410D3C", 0.0f, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, d.value);

    /* TPS: 41 11 40 -> 64 * 100 / 255 = 25.1% */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("411140", 0.0f, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 25.1f, d.value);

    /* ATRV com offset calibravel */
    TEST_ASSERT_TRUE(obd_reader_decode_clean_response("14.1V", -0.3f, &d));
    TEST_ASSERT_TRUE(d.is_voltage);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 13.8f, d.value);
    TEST_ASSERT_FALSE(obd_reader_decode_clean_response("25.0V", 0.0f, &d));
}

TEST_CASE("app_obd2 calcula consumo Civic, prioridade e CAR_STATE_ON", "[app_obd2]")
{
    reset_env();

    float flow = obd_reader_calc_civic_fuel_flow(40.0f, 2000.0f, 30.0f);
    TEST_ASSERT_TRUE(flow > 0.0f);
    float inst = obd_reader_calc_inst_consumption(60.0f, 2000.0f, flow);
    TEST_ASSERT_TRUE(inst > 5.0f && inst < 40.0f);

    /* Motor parado => consumo 0 */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, obd_reader_calc_civic_fuel_flow(40.0f, 0.0f, 30.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, obd_reader_calc_inst_consumption(0.0f, 800.0f, flow));

    /* Ciclo de prioridade de consumo: 4 voltas MAP/RPM/SPEED/TPS + IAT */
    TEST_ASSERT_EQUAL_HEX8(0x0B, obd_reader_select_consumption_priority_pid(0));
    TEST_ASSERT_EQUAL_HEX8(0x0C, obd_reader_select_consumption_priority_pid(1));
    TEST_ASSERT_EQUAL_HEX8(0x0D, obd_reader_select_consumption_priority_pid(2));
    TEST_ASSERT_EQUAL_HEX8(0x11, obd_reader_select_consumption_priority_pid(3));
    TEST_ASSERT_EQUAL_HEX8(0x0F, obd_reader_select_consumption_priority_pid(16));

    /* Resposta 41xx liga estado do carro */
    TEST_ASSERT_EQUAL(CAR_STATE_OFF, obd_reader_get_car_state());
    obd_reader_inject_response_for_test("41 05 82\r>");
    TEST_ASSERT_EQUAL(CAR_STATE_ON, obd_reader_get_car_state());

    reset_env();
}

TEST_CASE("app_obd2 efficiency_model curva, histerese, viagem e simulacao", "[app_obd2]")
{
    /* Curva esperada Civic LX 2005 */
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 8.0f, eff_model_expected_kml(20.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 15.1f, eff_model_expected_kml(60.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 18.7f, eff_model_expected_kml(80.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 22.3f, eff_model_expected_kml(100.0f));

    /* Faixa ideal de borboleta */
    float c = 0, mn = 0, mx = 0;
    eff_model_ideal_throttle(60.0f, &c, &mn, &mx);
    TEST_ASSERT_TRUE(mn < c && c < mx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 3.0f, mx - mn);

    eff_tracker_t tr;
    eff_tracker_init(&tr);
    for (int i = 0; i < 6; i++) {
        eff_tracker_update(&tr, 2.0f, 75.0f, 0.0012f, 17.5f, 16.0f, true, true);
    }
    eff_snapshot_t snap;
    eff_tracker_get_snapshot(&tr, &snap);
    TEST_ASSERT_TRUE(snap.trip_valid);
    TEST_ASSERT_TRUE(snap.trail_count >= 2);
    TEST_ASSERT_TRUE(snap.bounds.x_max >= 80.0f); /* Expandiu eixo X com histerese */

    eff_tracker_reset_trip(&tr);
    eff_tracker_get_snapshot(&tr, &snap);
    TEST_ASSERT_FALSE(snap.trip_valid);

    /* Simulacao */
    eff_sim_t sim;
    eff_sim_init(&sim);
    float sim_spd = 0.0f;
    eff_sim_step(&sim, 1.0f, &snap, &sim_spd);
    TEST_ASSERT_TRUE(sim_spd >= 10.0f && snap.live_valid && snap.trip_valid);
}

TEST_CASE("app_obd2 logger e storage respeitam limites e formatacao", "[app_obd2]")
{
    reset_env();

    TEST_ASSERT_EQUAL(OBD_SD_ACTION_NONE,
                      obd_logger_eval_storage_action(512ULL * 1024ULL * 1024ULL));
    TEST_ASSERT_EQUAL(OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD,
                      obd_logger_eval_storage_action(200ULL * 1024ULL * 1024ULL));
    TEST_ASSERT_EQUAL(OBD_SD_ACTION_CRITICAL_DELETE_PENDING,
                      obd_logger_eval_storage_action(32ULL * 1024ULL * 1024ULL));

    char row[128];
    TEST_ASSERT_TRUE(obd_logger_format_csv_row(1735264512U, "05", "Arrefecimento", 90.0f, "oC", row, sizeof(row)) > 0);
    TEST_ASSERT_TRUE(strstr(row, "1735264512,05,Arrefecimento,90.00,oC") != NULL);

    char path[96];
    TEST_ASSERT_FALSE(obd_logger_build_synced_filename("/sdcard", 1000U, path, sizeof(path)));
    TEST_ASSERT_TRUE(obd_logger_build_synced_filename("/sdcard", 1735264512U, path, sizeof(path)));
    TEST_ASSERT_TRUE(strstr(path, "/sdcard/obd_") == path);

    /* Storage clamp */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -5.0f, obd_storage_clamp_voltage_offset(-10.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, obd_storage_clamp_voltage_offset(9.0f));
    TEST_ASSERT_TRUE(obd_storage_save_voltage_offset(-0.4f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -0.4f, obd_storage_load_voltage_offset());

    uint8_t mac_in[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    uint8_t mac_out[6] = {0};
    TEST_ASSERT_TRUE(obd_storage_save_mac(mac_in));
    obd_storage_load_mac(mac_out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(mac_in, mac_out, 6);

    reset_env();
}

TEST_CASE("app_obd2 lifecycle aloca no start, segura radios e libera no stop", "[app_obd2]")
{
    reset_env();
    app_manager_init(NULL);
    TEST_ASSERT_TRUE(app_manager_register(app_obd2_get_desc()));

    TEST_ASSERT_FALSE(app_obd2_is_running());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_FALSE(phone_sync_is_active());

    TEST_ASSERT_TRUE(app_manager_launch("app_obd2"));
    TEST_ASSERT_TRUE(app_obd2_is_running());
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_TRUE(phone_sync_is_active());
    TEST_ASSERT_FALSE(app_manager_wants_keep_screen_on());

    app_obd2_set_sim_mode(true);
    TEST_ASSERT_TRUE(app_manager_wants_keep_screen_on());
    app_obd2_set_sim_mode(false);
    TEST_ASSERT_FALSE(app_manager_wants_keep_screen_on());

    TEST_ASSERT_TRUE(app_manager_stop_active());
    TEST_ASSERT_FALSE(app_obd2_is_running());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_FALSE(phone_sync_is_active());
    TEST_ASSERT_FALSE(wifi_service_is_active());

    reset_env();
}
