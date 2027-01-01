#include <math.h>
#include <string.h>
#include <time.h>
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
#include "storage_service.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_vfs_fat.h"
#include "wear_levelling.h"
#endif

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
    TEST_ASSERT_TRUE(obd_reader_is_elm_error("BUSINIT:...UNABLETOCONNECT"));
    TEST_ASSERT_FALSE(obd_reader_is_elm_error("BUSINIT:...4100BE3EB000"));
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

    /* Mascara 4100: habilita apenas 01, 03, 04 (bits 31, 29, 28) e desabilita 02 */
    uint32_t mask = 0U;
    TEST_ASSERT_TRUE(obd_reader_parse_pid_00_mask("41 00 B0 00 00 00\r>", &mask));
    TEST_ASSERT_EQUAL_HEX32(0xB0000000U, mask);
    TEST_ASSERT_FALSE(obd_reader_parse_pid_00_mask("41 00 B0 00", &mask));
    obd_reader_apply_pid_00_mask(mask);
    TEST_ASSERT_TRUE(obd_reader_is_pid_supported(0x01));
    TEST_ASSERT_FALSE(obd_reader_is_pid_supported(0x02));
    TEST_ASSERT_TRUE(obd_reader_is_pid_supported(0x03));
    TEST_ASSERT_TRUE(obd_reader_is_pid_supported(0x04));
    TEST_ASSERT_FALSE(obd_reader_is_pid_supported(0x06));
    uint8_t lp1 = obd_reader_select_next_low_priority_pid();
    uint8_t lp2 = obd_reader_select_next_low_priority_pid();
    uint8_t lp3 = obd_reader_select_next_low_priority_pid();
    TEST_ASSERT_EQUAL_HEX8(0x01, lp1);
    TEST_ASSERT_EQUAL_HEX8(0x03, lp2);
    TEST_ASSERT_EQUAL_HEX8(0x04, lp3);

    /* OFF -> ON zera viagem */
    obd_reader_set_car_state(CAR_STATE_OFF);
    TEST_ASSERT_EQUAL(CAR_STATE_OFF, obd_reader_get_car_state());
    obd_reader_set_car_state(CAR_STATE_ON);
    TEST_ASSERT_EQUAL(CAR_STATE_ON, obd_reader_get_car_state());

    /* BUSINIT concatenado com 4100 valido liga o carro e aplica mascara de PIDs */
    obd_reader_set_car_state(CAR_STATE_OFF);
    obd_reader_inject_response_for_test("BUS INIT: ...41 00 BE 3E B0 00\r>");
    TEST_ASSERT_EQUAL(CAR_STATE_ON, obd_reader_get_car_state());
    TEST_ASSERT_TRUE(obd_reader_is_pid_supported(0x05));
    TEST_ASSERT_FALSE(obd_reader_is_pid_supported(0x02));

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
                      obd_logger_eval_storage_action(1024ULL * 1024ULL * 1024ULL));
    TEST_ASSERT_EQUAL(OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD,
                      obd_logger_eval_storage_action(512ULL * 1024ULL * 1024ULL));
    TEST_ASSERT_EQUAL(OBD_SD_ACTION_CRITICAL_DELETE_PENDING,
                      obd_logger_eval_storage_action(32ULL * 1024ULL * 1024ULL));

    /* Fronteiras FIFO 1024 MB / 64 MB */
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_NONE, obd_logger_decide_sd_cleanup(1025ULL, true, true));
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_DELETE_UPLOADED, obd_logger_decide_sd_cleanup(1024ULL, true, true));
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_TRIGGER_UPLOAD, obd_logger_decide_sd_cleanup(1024ULL, false, true));
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_NONE, obd_logger_decide_sd_cleanup(500ULL, false, false));
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_TRIGGER_UPLOAD, obd_logger_decide_sd_cleanup(64ULL, false, true));
    TEST_ASSERT_EQUAL(OBD_SD_CLEANUP_DELETE_PENDING_CRITICAL, obd_logger_decide_sd_cleanup(63ULL, false, true));

    char row[160];
    TEST_ASSERT_TRUE(obd_logger_format_csv_row(12.345678, "05", "Arrefecimento", 90.0f, "oC",
                                               "-23.5505", "-46.6333", row, sizeof(row)) > 0);
    TEST_ASSERT_TRUE(strstr(row, "12.345678,05,Arrefecimento,90.00,oC,-23.5505,-46.6333") != NULL);
    TEST_ASSERT_TRUE(obd_logger_format_csv_row(1.0, "0C", "RPM", 900.0f, "rpm",
                                               "", "", row, sizeof(row)) > 0);
    TEST_ASSERT_EQUAL_STRING("1.000000,0C,RPM,900.00,rpm,,\n", row);

    char path[128];
    TEST_ASSERT_FALSE(obd_logger_build_synced_filename("/sdcard", 1000U, false, path, sizeof(path)));
    TEST_ASSERT_TRUE(obd_logger_build_synced_filename("/sdcard", 1767225600U, false, path, sizeof(path)));
    TEST_ASSERT_TRUE(strstr(path, ".csv") != NULL);
    TEST_ASSERT_TRUE(strstr(path, " Desligado.csv") == NULL);
    TEST_ASSERT_TRUE(obd_logger_build_synced_filename("/sdcard", 1767225600U, true, path, sizeof(path)));
    TEST_ASSERT_TRUE(strstr(path, " Desligado.csv") != NULL);

    char renamed[128];
    TEST_ASSERT_TRUE(obd_logger_build_renamed_path("/sdcard/1970-01-01 00-00-10 Desligado.csv",
                                                   "/sdcard", "2026-12-28 08-30-00",
                                                   renamed, sizeof(renamed)));
    TEST_ASSERT_EQUAL_STRING("/sdcard/2026-12-28 08-30-00 Desligado.csv", renamed);
    TEST_ASSERT_TRUE(obd_logger_build_renamed_path("/sdcard/1970-01-01 00-00-10.csv",
                                                   "/sdcard", "2026-12-28 08-30-00",
                                                   renamed, sizeof(renamed)));
    TEST_ASSERT_EQUAL_STRING("/sdcard/2026-12-28 08-30-00.csv", renamed);

    char enc[128];
    TEST_ASSERT_TRUE(obd_logger_url_encode_filename("2026-12-28 08-30-00 Desligado.csv",
                                                    enc, sizeof(enc)) > 0);
    TEST_ASSERT_EQUAL_STRING("2026-12-28%2008-30-00%20Desligado.csv", enc);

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

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static uint64_t s_test_fs_free_bytes = 512ULL * 1024ULL * 1024ULL;
static bool test_fs_is_mounted(void) { return true; }
static uint64_t test_fs_get_size(void) { return 512ULL * 1024ULL * 1024ULL; }
static uint64_t test_fs_get_free(void) { return s_test_fs_free_bytes; }
static const char *test_fs_get_mp(void) { return "/test_sd"; }

static bool file_exists(const char *path)
{
    struct stat st;
    return (stat(path, &st) == 0);
}

static bool file_contains(const char *path, const char *needle)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return false;
    }
    char buf[512];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    return (strstr(buf, needle) != NULL);
}

static void clean_dir(const char *mp)
{
    DIR *dir = opendir(mp);
    if (dir == NULL) {
        return;
    }
    struct dirent *ent;
    char p[288];
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(p, sizeof(p), "%s/%s", mp, ent->d_name);
        (void)unlink(p);
    }
    closedir(dir);
}

static void create_dummy_file(const char *path)
{
    FILE *f = fopen(path, "w");
    if (f != NULL) {
        fputs("dummy\n", f);
        fclose(f);
    }
}

TEST_CASE("obd_logger sem SD degrada graciosamente e opera CSV real em particao FAT", "[app_obd2][fs][hw]")
{
    reset_env();

    /* Parte A: ausencia real de cartao SD no SuperMini */
    storage_service_set_ops(NULL);
    TEST_ASSERT_FALSE(storage_service_sdcard_is_mounted());
    char list_buf[128] = {0};
    TEST_ASSERT_EQUAL_INT(0, obd_logger_list_sd_files(list_buf, sizeof(list_buf)));

    /* Parte B: particao FAT real wear-levelling em Flash (test_fs) */
    wl_handle_t wl_handle = WL_INVALID_HANDLE;
    const esp_vfs_fat_mount_config_t mount_cfg = {
        .max_files = 6,
        .format_if_mount_failed = true,
        .allocation_unit_size = CONFIG_WL_SECTOR_SIZE,
    };
    esp_err_t merr = esp_vfs_fat_spiflash_mount_rw_wl("/test_sd", "test_fs", &mount_cfg, &wl_handle);
    TEST_ASSERT_EQUAL(ESP_OK, merr);
    clean_dir("/test_sd");

    s_test_fs_free_bytes = 512ULL * 1024ULL * 1024ULL;
    storage_service_ops_t fs_ops = {
        .is_mounted = test_fs_is_mounted,
        .get_size = test_fs_get_size,
        .get_free_bytes = test_fs_get_free,
        .get_mount_point = test_fs_get_mp,
    };
    storage_service_set_ops(&fs_ops);

    /* Relogio antes de 2026 -> grava com data 1970 Desligado.csv */
    struct timeval tv = {.tv_sec = 100000, .tv_usec = 0};
    settimeofday(&tv, NULL);

    TEST_ASSERT_TRUE(obd_logger_start(""));
    obd_logger_write_row("0C", "RPM", 1850.0f, "rpm");
    obd_logger_write_row("05", "Coolant", 90.0f, "C");
    obd_logger_clear_active_file(); /* forca flush imediato do batch */
    vTaskDelay(pdMS_TO_TICKS(350));

    char old_path[128];
    TEST_ASSERT_TRUE(obd_logger_build_synced_filename("/test_sd", 100000U, true, old_path, sizeof(old_path)) == false);
    /* Usa formatacao manual pois epoch 100000 < 1700000000 */
    time_t t_old = 100000;
    struct tm tm_old;
    localtime_r(&t_old, &tm_old);
    char tstr_old[32];
    strftime(tstr_old, sizeof(tstr_old), "%Y-%m-%d %H-%M-%S", &tm_old);
    snprintf(old_path, sizeof(old_path), "/test_sd/%s Desligado.csv", tstr_old);
    TEST_ASSERT_TRUE(file_exists(old_path));
    TEST_ASSERT_TRUE(file_contains(old_path, OBD_LOG_CSV_HEADER));
    TEST_ASSERT_TRUE(file_contains(old_path, ",0C,RPM,1850.00,rpm,,"));

    /* Nova gravacao antes do sync + sincronizacao de relogio (>= 3600s) -> renomeia preservando Desligado.csv */
    obd_logger_write_row("0D", "Speed", 60.0f, "km/h");
    vTaskDelay(pdMS_TO_TICKS(100));
    tv.tv_sec = 1767225600;
    settimeofday(&tv, NULL);
    obd_logger_on_time_synced();
    vTaskDelay(pdMS_TO_TICKS(350));

    char expected_path[128];
    TEST_ASSERT_TRUE(obd_logger_build_synced_filename("/test_sd", 1767225600U, true,
                                                      expected_path, sizeof(expected_path)));
    TEST_ASSERT_TRUE(file_exists(expected_path));

    /* Fecha arquivo ativo e cria dois .csv.uploaded antigos para testar FIFO (apaga 1 por vez) */
    obd_logger_clear_active_file();
    vTaskDelay(pdMS_TO_TICKS(200));
    create_dummy_file("/test_sd/2026-01-01 00-00-01.csv.uploaded");
    create_dummy_file("/test_sd/2026-01-02 00-00-01.csv.uploaded");
    create_dummy_file("/test_sd/2026-01-03 00-00-01.csv");
    s_test_fs_free_bytes = 500ULL * 1024ULL * 1024ULL;
    obd_logger_write_row("0D", "Speed", 60.0f, "km/h");
    obd_logger_clear_active_file();
    vTaskDelay(pdMS_TO_TICKS(350));

    /* Em iteracao critica (<64MB), pendente mais antigo e removido mas arquivo novo sobrevive */
    s_test_fs_free_bytes = 32ULL * 1024ULL * 1024ULL;
    obd_logger_write_row("0B", "MAP", 45.0f, "kPa");
    obd_logger_clear_active_file();
    vTaskDelay(pdMS_TO_TICKS(350));

    TEST_ASSERT_FALSE(file_exists("/test_sd/2026-01-01 00-00-01.csv.uploaded"));
    TEST_ASSERT_FALSE(file_exists("/test_sd/2026-01-03 00-00-01.csv"));

    obd_logger_stop();
    storage_service_set_ops(NULL);
    (void)esp_vfs_fat_spiflash_unmount_rw_wl("/test_sd", wl_handle);
    reset_env();
}
#endif
