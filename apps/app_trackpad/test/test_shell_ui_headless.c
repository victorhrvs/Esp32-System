#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "unity.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "lvgl.h"

#include "shell_ui.h"
#include "app_manager.h"
#include "app_clock.h"
#include "app_obd2.h"
#include "app_trackpad.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "ota_service.h"
#include "system_hal.h"
#include "phone_sync.h"
#include "storage_service.h"
#include "obd_reader.h"
#include "obd_storage.h"
#include "trackpad_storage.h"

static uint16_t s_rot_deg = 0U;
static uint8_t s_bright = 80U;

static bool noop_ok(void) { return true; }
static void noop_void(void) {}
static bool noop_wifi_str(const char *a, const char *b) { (void)a; (void)b; return true; }
static bool noop_wifi_mac(uint8_t m[6]) { memset(m, 0x22, 6); return true; }
static bool noop_ota_start_http(bool o, bool l) { (void)o; (void)l; return true; }
static uint32_t noop_rng(void) { return 0x12345678U; }
static uint32_t noop_now(void) { return (uint32_t)lv_tick_get(); }
static bool noop_ota_begin(size_t s) { (void)s; return true; }
static bool noop_ota_write(const uint8_t *d, size_t l) { (void)d; (void)l; return true; }
static bool noop_hal(system_hal_info_t *out)
{
    snprintf(out->chip_name, sizeof(out->chip_name), "ESP32-S3 (UI test)");
    out->cpu_freq_mhz = 240;
    out->has_temp = true;
    out->chip_temp_c = 38.0f;
    out->ram_free_bytes = 200000;
    out->ram_total_bytes = 320000;
    out->flash_free_bytes = 1000000;
    out->flash_total_bytes = 3000000;
    out->sd_mounted = false;
    return true;
}

static bool noop_fs_mounted(void) { return false; }
static uint64_t noop_fs_zero(void) { return 0ULL; }
static const char *noop_fs_mp(void) { return "/sdcard"; }

static void apply_rot_deg(uint16_t deg)
{
    s_rot_deg = deg;
    lv_display_t *d = lv_display_get_default();
    if (d == NULL) {
        return;
    }
    lv_display_rotation_t r = LV_DISPLAY_ROTATION_0;
    switch (deg) {
        case 90:  r = LV_DISPLAY_ROTATION_90;  break;
        case 180: r = LV_DISPLAY_ROTATION_180; break;
        case 270: r = LV_DISPLAY_ROTATION_270; break;
        default:  r = LV_DISPLAY_ROTATION_0;   break;
    }
    lv_display_set_rotation(d, r);
    shell_ui_on_rotation_changed();
}

static uint16_t cfg_get_rotation(void) { return s_rot_deg; }
static uint16_t cfg_toggle_rotation(void)
{
    uint16_t next = (uint16_t)((s_rot_deg + 90U) % 360U);
    apply_rot_deg(next);
    return next;
}
static uint8_t cfg_get_brightness(void) { return s_bright; }
static void cfg_set_brightness(uint8_t b, bool persist) { (void)persist; s_bright = b; }
static void cfg_on_activity(void) {}
static void cfg_set_orientation(app_orientation_t orient)
{
    if (orient == APP_ORIENTATION_PORTRAIT_0) {
        apply_rot_deg(90);
    } else if (orient == APP_ORIENTATION_PORTRAIT_180) {
        apply_rot_deg(270);
    } else {
        apply_rot_deg(0);
    }
}
static bool cfg_get_multitouch(app_multitouch_state_t *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    return true;
}

static void pump_lvgl(int frames)
{
    for (int i = 0; i < frames; i++) {
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

static void send_hid(hid_action_t act)
{
    hid_event_t ev = {
        .action = act,
        .source = HID_SRC_KEYBOARD,
        .pressed = true,
    };
    shell_ui_handle_hid_event(&ev);
    pump_lvgl(2);
    ev.pressed = false;
    shell_ui_handle_hid_event(&ev);
    pump_lvgl(2);
}

static void install_ui_mocks(void)
{
    ble_service_reset_for_test();
    wifi_service_reset_for_test();
    phone_sync_reset_for_test();
    obd_reader_reset_for_test();
    obd_storage_reset_for_test();
    trackpad_storage_reset_for_test();

    ble_service_ops_t bops = {
        .init_stack = noop_ok,
        .deinit_stack = noop_void,
        .start_scan = noop_ok,
        .stop_scan = noop_void,
    };
    ble_service_set_ops(&bops);

    wifi_service_ops_t wops = {
        .init_stack = noop_ok,
        .deinit_stack = noop_void,
        .connect_sta = noop_wifi_str,
        .disconnect_sta = noop_void,
        .start_softap = noop_wifi_str,
        .stop_softap = noop_void,
        .get_mac = noop_wifi_mac,
    };
    wifi_service_set_ops(&wops);

    ota_service_ops_t oops = {
        .rng = noop_rng,
        .now_ms = noop_now,
        .start_http = noop_ota_start_http,
        .stop_http = noop_void,
        .restart_device = noop_void,
        .ota_begin = noop_ota_begin,
        .ota_write = noop_ota_write,
        .ota_end = noop_ok,
        .ota_abort = noop_void,
        .ota_set_boot = noop_ok,
    };
    ota_service_set_ops(&oops);
    system_hal_set_provider(noop_hal);

    storage_service_ops_t sops = {
        .is_mounted = noop_fs_mounted,
        .get_size = noop_fs_zero,
        .get_free_bytes = noop_fs_zero,
        .get_mount_point = noop_fs_mp,
    };
    storage_service_set_ops(&sops);
}

static void remove_ui_mocks(void)
{
    ota_service_stop_log_session();
    ota_service_stop_ota();
    ota_service_set_ops(NULL);
    wifi_service_set_ops(NULL);
    ble_service_reset_for_test();
    phone_sync_reset_for_test();
    obd_reader_reset_for_test();
    obd_storage_reset_for_test();
    trackpad_storage_reset_for_test();
    storage_service_set_ops(NULL);
    system_hal_set_provider(NULL);
    app_manager_reset();
}

static void run_full_ui_cycle(void)
{
    s_rot_deg = 0U;
    lv_display_t *disp = lv_display_get_default();
    TEST_ASSERT_NOT_NULL(disp);
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_0);

    shell_ui_config_t cfg = {
        .get_rotation = cfg_get_rotation,
        .on_toggle_rotation = cfg_toggle_rotation,
        .get_brightness = cfg_get_brightness,
        .on_set_brightness = cfg_set_brightness,
        .on_user_activity = cfg_on_activity,
        .on_set_orientation = cfg_set_orientation,
        .get_multitouch = cfg_get_multitouch,
    };

    shell_ui_init(&cfg);
    TEST_ASSERT_TRUE(app_manager_register(app_clock_get_desc()));
    TEST_ASSERT_TRUE(app_manager_register(app_obd2_get_desc()));
    TEST_ASSERT_TRUE(app_manager_register(app_trackpad_get_desc()));
    shell_ui_refresh_launcher();
    pump_lvgl(6);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(2, shell_ui_get_total_cols());

    /* System Info */
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    pump_lvgl(4);

    /* Settings + navegacao HID ate "Formatar SD" + modal (NUNCA confirmar Formatar!) */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    pump_lvgl(4);
    int count = shell_ui_get_focus_count();
    TEST_ASSERT_GREATER_THAN_INT(1, count);

    /* Foca primeiro item e desce ate o ultimo (Formatar SD) */
    send_hid(HID_ACTION_DOWN);
    for (int i = 0; i < count + 2; i++) {
        if (shell_ui_get_focus_index() == count - 1) {
            break;
        }
        send_hid(HID_ACTION_DOWN);
    }
    TEST_ASSERT_EQUAL_INT(count - 1, shell_ui_get_focus_index());

    /* Abre modal "Formatar SD" */
    send_hid(HID_ACTION_ENTER);
    pump_lvgl(4);
    TEST_ASSERT_EQUAL_INT(2, shell_ui_get_focus_count());
    TEST_ASSERT_EQUAL_INT(0, shell_ui_get_focus_index()); /* Cancelar */

    send_hid(HID_ACTION_RIGHT);
    TEST_ASSERT_EQUAL_INT(1, shell_ui_get_focus_index()); /* Formatar */
    send_hid(HID_ACTION_LEFT);
    TEST_ASSERT_EQUAL_INT(0, shell_ui_get_focus_index()); /* Cancelar */

    /* Fecha com Cancelar (index 0 verificado acima) */
    TEST_ASSERT_EQUAL_INT(0, shell_ui_get_focus_index());
    send_hid(HID_ACTION_ENTER);
    pump_lvgl(4);
    TEST_ASSERT_GREATER_THAN_INT(2, shell_ui_get_focus_count());

    /* Demais subtelas */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    pump_lvgl(4);
    shell_ui_pop_subscreen();
    pump_lvgl(3);

    shell_ui_push_subscreen(SHELL_SUBSCREEN_OTA);
    pump_lvgl(4);
    shell_ui_pop_subscreen();
    pump_lvgl(3);

    shell_ui_push_subscreen(SHELL_SUBSCREEN_GITHUB_OTA);
    pump_lvgl(4);
    shell_ui_pop_subscreen();
    pump_lvgl(3);

    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_LOGS);
    pump_lvgl(4);
    shell_ui_pop_subscreen();
    pump_lvgl(3);

    shell_ui_handle_home_button();
    pump_lvgl(4);

    /* Rotacao 4-vias (90, 180, 270, 0) */
    apply_rot_deg(90);
    pump_lvgl(6);
    TEST_ASSERT_EQUAL_INT(172, lv_display_get_horizontal_resolution(disp));
    TEST_ASSERT_EQUAL_INT(320, lv_display_get_vertical_resolution(disp));

    apply_rot_deg(180);
    pump_lvgl(6);
    TEST_ASSERT_EQUAL_INT(320, lv_display_get_horizontal_resolution(disp));
    TEST_ASSERT_EQUAL_INT(172, lv_display_get_vertical_resolution(disp));

    apply_rot_deg(270);
    pump_lvgl(6);
    TEST_ASSERT_EQUAL_INT(172, lv_display_get_horizontal_resolution(disp));
    TEST_ASSERT_EQUAL_INT(320, lv_display_get_vertical_resolution(disp));

    apply_rot_deg(0);
    pump_lvgl(6);
    TEST_ASSERT_EQUAL_INT(320, lv_display_get_horizontal_resolution(disp));
    TEST_ASSERT_EQUAL_INT(172, lv_display_get_vertical_resolution(disp));

    /* Abertura e saida dos 3 aplicativos */
    TEST_ASSERT_TRUE(shell_ui_open_app("app_clock"));
    pump_lvgl(5);
    TEST_ASSERT_NOT_NULL(app_manager_get_active());
    shell_ui_exit_app();
    pump_lvgl(5);
    TEST_ASSERT_NULL(app_manager_get_active());

    TEST_ASSERT_TRUE(shell_ui_open_app("app_obd2"));
    pump_lvgl(5);
    TEST_ASSERT_NOT_NULL(app_manager_get_active());
    shell_ui_exit_app();
    pump_lvgl(5);
    TEST_ASSERT_NULL(app_manager_get_active());

    TEST_ASSERT_TRUE(shell_ui_open_app("app_trackpad"));
    pump_lvgl(5);
    TEST_ASSERT_NOT_NULL(app_manager_get_active());
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    pump_lvgl(4);
    shell_ui_pop_subscreen();
    pump_lvgl(3);
    shell_ui_exit_app();
    pump_lvgl(5);
    TEST_ASSERT_NULL(app_manager_get_active());

    shell_ui_deinit();
    pump_lvgl(6);
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_0);
    lv_obj_clean(lv_screen_active());
    app_manager_reset();
}

TEST_CASE("shell_ui headless LVGL: telas, apps, rotacao 4-vias, msgbox HID e heap", "[core][lvgl][hw]")
{
    install_ui_mocks();

    /* 1 ciclo de warm-up (estabiliza caches internos LVGL/tema/fontes) */
    run_full_ui_cycle();
    pump_lvgl(10);
    vTaskDelay(pdMS_TO_TICKS(30));

    size_t heap_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    /* 3 ciclos completos medidos */
    for (int c = 0; c < 3; c++) {
        run_full_ui_cycle();
    }
    pump_lvgl(10);
    vTaskDelay(pdMS_TO_TICKS(30));

    size_t heap_after = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    int32_t heap_lost = (int32_t)heap_before - (int32_t)heap_after;
    uint32_t stack_free = (uint32_t)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t));

    printf("[lvgl_headless] heap_before=%u heap_after=%u delta_lost=%ldB stack_free=%uB\n",
           (unsigned)heap_before,
           (unsigned)heap_after,
           (long)heap_lost,
           (unsigned)stack_free);

    remove_ui_mocks();
    lv_display_set_rotation(lv_display_get_default(), LV_DISPLAY_ROTATION_0);
    lv_obj_clean(lv_screen_active());

    TEST_ASSERT_LESS_OR_EQUAL_INT32(256, heap_lost);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1024U, stack_free);
}
#endif
