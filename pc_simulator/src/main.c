#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "pc_display.h"
#include "pc_mocks.h"
#include "shell_ui.h"
#include "app_manager.h"
#include "app_example.h"
#include "ble_service.h"

static HWND s_hwnd = NULL;
static bool s_key_prev[256] = {0};

static bool key_just_pressed(int vk)
{
    if (vk < 0 || vk >= 256) {
        return false;
    }
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool fired = down && !s_key_prev[vk];
    s_key_prev[vk] = down;
    return fired;
}

static void poll_shortcuts(void)
{
    if (s_hwnd == NULL || GetForegroundWindow() != s_hwnd) {
        return;
    }
    if (key_just_pressed('H') || key_just_pressed(VK_ESCAPE)) {
        shell_ui_handle_home_button();
    }
    if (key_just_pressed('R')) {
        (void)pc_mocks_toggle_rotation();
    }
    if (key_just_pressed('T')) {
        pc_mocks_trigger_example();
    }
}

static void sim_timer_cb(lv_timer_t *t)
{
    (void)t;
    poll_shortcuts();
}

static void run_frames(int frames)
{
    for (int i = 0; i < frames; i++) {
        (void)pc_display_pump_events();
        (void)lv_timer_handler();
        Sleep(16);
    }
}

static bool assert_snap_case(int w, int h, WPARAM edge, int expected)
{
    int got = pc_display_snap_zoom(w, h, edge);
    if (got != expected) {
        fprintf(stderr, "FAIL: snap_zoom(%d, %d, %llu) expected %d got %d\n",
                w, h, (unsigned long long)edge, expected, got);
        return false;
    }
    return true;
}

static int run_smoke_test(lv_display_t *disp, int initial_zoom)
{
    /* 0. Pixel-perfect window sizing & integer snap boundaries */
    int cw = 0;
    int ch = 0;
    if (!pc_display_get_client_size(&cw, &ch) ||
        cw != PC_DISPLAY_HOR_RES * initial_zoom ||
        ch != PC_DISPLAY_VER_RES * initial_zoom) {
        fprintf(stderr, "FAIL: initial client size expected %dx%d got %dx%d\n",
                PC_DISPLAY_HOR_RES * initial_zoom,
                PC_DISPLAY_VER_RES * initial_zoom, cw, ch);
        return 1;
    }

    if (!assert_snap_case(0, 0, 0, 1) ||
        !assert_snap_case(-100, -50, 0, 1) ||
        !assert_snap_case(320, 172, 0, 1) ||
        !assert_snap_case(479, 257, 0, 1) ||
        !assert_snap_case(480, 258, 0, 2) ||
        !assert_snap_case(960, 516, 0, 3) ||
        !assert_snap_case(1920, 1032, 0, 6) ||
        !assert_snap_case(5000, 5000, 0, 6) ||
        !assert_snap_case(479, 172, WMSZ_RIGHT, 1) ||
        !assert_snap_case(480, 172, WMSZ_RIGHT, 2) ||
        !assert_snap_case(320, 257, WMSZ_BOTTOM, 1) ||
        !assert_snap_case(320, 258, WMSZ_BOTTOM, 2)) {
        return 1;
    }

    if (!pc_display_set_zoom(2)) {
        fprintf(stderr, "FAIL: pc_display_set_zoom(2) returned false\n");
        return 1;
    }
    run_frames(2);
    if (!pc_display_get_client_size(&cw, &ch) ||
        pc_display_get_zoom() != 2 ||
        cw != 640 || ch != 344) {
        fprintf(stderr, "FAIL: zoom 2x expected 640x344 got %dx%d (zoom=%d)\n",
                cw, ch, pc_display_get_zoom());
        return 1;
    }

    /* Lower clamp boundary */
    (void)pc_display_set_zoom(0);
    run_frames(2);
    if (!pc_display_get_client_size(&cw, &ch) ||
        pc_display_get_zoom() != 1 ||
        cw != 320 || ch != 172) {
        fprintf(stderr, "FAIL: zoom 0 clamp expected 320x172 (zoom=1) got %dx%d (zoom=%d)\n",
                cw, ch, pc_display_get_zoom());
        return 1;
    }

    /* Upper clamp boundary */
    (void)pc_display_set_zoom(99);
    run_frames(2);
    if (!pc_display_get_client_size(&cw, &ch) ||
        pc_display_get_zoom() != 6 ||
        cw != 1920 || ch != 1032) {
        fprintf(stderr, "FAIL: zoom 99 clamp expected 1920x1032 (zoom=6) got %dx%d (zoom=%d)\n",
                cw, ch, pc_display_get_zoom());
        return 1;
    }

    /* Restore initial zoom */
    (void)pc_display_set_zoom(initial_zoom);
    run_frames(2);
    if (!pc_display_get_client_size(&cw, &ch) ||
        pc_display_get_zoom() != initial_zoom ||
        cw != PC_DISPLAY_HOR_RES * initial_zoom ||
        ch != PC_DISPLAY_VER_RES * initial_zoom) {
        fprintf(stderr, "FAIL: failed restoring zoom %dx, got %dx%d (zoom=%d)\n",
                initial_zoom, cw, ch, pc_display_get_zoom());
        return 1;
    }

    /* Rotation toggle (180 deg and back to 0 deg) */
    (void)pc_mocks_toggle_rotation();
    run_frames(2);
    if (lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_180) {
        fprintf(stderr, "FAIL: rotation toggle should set LV_DISPLAY_ROTATION_180\n");
        return 1;
    }
    (void)pc_mocks_toggle_rotation();
    run_frames(2);
    if (lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_0) {
        fprintf(stderr, "FAIL: second rotation toggle should restore LV_DISPLAY_ROTATION_0\n");
        return 1;
    }
    /* 1. Launcher -> System Info -> Configurações -> Sincronizar BLE -> Voltar */
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(4);

    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    run_frames(4);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SETTINGS) {
        fprintf(stderr, "FAIL: settings subscreen not open\n");
        return 1;
    }

    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    run_frames(4);
    if (!ble_service_is_active()) {
        fprintf(stderr, "FAIL: BLE should be acquired on scan screen\n");
        return 1;
    }

    /* Swipe right pops BLE -> Settings */
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(3);
    if (ble_service_is_active()) {
        fprintf(stderr, "FAIL: BLE should be released after closing scan screen\n");
        return 1;
    }
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SETTINGS) {
        fprintf(stderr, "FAIL: should pop back to settings\n");
        return 1;
    }

    /* Swipe right pops Settings -> System Info */
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(3);

    /* 2. Launch app_example (opens at Col 1) */
    if (!shell_ui_open_app("app_example")) {
        fprintf(stderr, "FAIL: failed opening app_example\n");
        return 1;
    }
    run_frames(4);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: app should open on col 1\n");
        return 1;
    }

    /* Tick counter before entering Exit warning */
    app_manager_tick(1000);
    app_manager_tick(1000);
    uint32_t before_exit_warn = app_example_get_counter();
    if (before_exit_warn < 2) {
        fprintf(stderr, "FAIL: counter did not advance\n");
        return 1;
    }

    /* 3. Swipe right from Page 1 -> Exit App warning (Col 0) without stopping app */
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(4);
    if (shell_ui_get_current_col() != 0 || !app_example_is_running()) {
        fprintf(stderr, "FAIL: Exit warning must keep app running on col 0\n");
        return 1;
    }

    /* Counter keeps advancing on Exit screen */
    app_manager_tick(1000);

    /* 4. Swipe left returns to app seamlessly with preserved counter */
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(4);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: swipe left from exit should return to col 1\n");
        return 1;
    }
    if (app_example_get_counter() <= before_exit_warn) {
        fprintf(stderr, "FAIL: counter did not stay alive across exit warning\n");
        return 1;
    }

    /* 5. Page 2 -> System Info -> App Settings */
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(3);

    /* 6. Home exits cleanly to Launcher and frees app */
    shell_ui_handle_home_button();
    run_frames(4);
    if (app_example_is_running() || shell_ui_get_current_col() != 0) {
        fprintf(stderr, "FAIL: home should exit app and return to Launcher col 0\n");
        return 1;
    }

    printf("SMOKE_TEST_OK\n");
    fflush(stdout);
    return 0;
}

static void print_help(int zoom)
{
    printf("=== ESP32-S3 Modular System - PC Simulator (320x172 @ %dx) ===\n", zoom);
    printf("Mouse drag left/right : Swipe entre telas / Exit App / Voltar\n");
    printf("Window border drag    : Redimensionar em escala inteira (1x..6x)\n");
    printf("H ou Esc = Home (Launcher) | R = Rotacionar 90/270 | T = Gatilho Exemplo\n");
    printf("===============================================================\n");
    fflush(stdout);
}

static void enable_dpi_awareness(void)
{
    typedef BOOL (WINAPI *set_dpi_ctx_fn_t)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != NULL) {
        FARPROC proc = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (proc != NULL) {
            set_dpi_ctx_fn_t fn = NULL;
            memcpy(&fn, &proc, sizeof(fn));
            /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
            if (fn((HANDLE)(intptr_t)-4)) {
                return;
            }
        }
    }
    (void)SetProcessDPIAware();
}

int main(int argc, char **argv)
{
    int zoom = 3;
    bool smoke_test = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--smoke-test") == 0) {
            smoke_test = true;
        } else if (strncmp(argv[i], "--zoom=", 7) == 0) {
            int parsed = atoi(argv[i] + 7);
            if (parsed >= 1 && parsed <= 6) {
                zoom = parsed;
            }
        }
    }

    enable_dpi_awareness();
    lv_init();
    lv_display_t *disp = pc_display_init(L"ESP32-S3 Modular System (320x172)", zoom);
    if (disp == NULL) {
        fprintf(stderr, "Falha ao criar janela do simulador Win32.\n");
        return 1;
    }

    s_hwnd = pc_display_get_hwnd();

    shell_ui_config_t ui_cfg = {
        .get_rotation = pc_mocks_get_rotation,
        .on_toggle_rotation = pc_mocks_toggle_rotation,
        .get_brightness = pc_mocks_get_brightness,
        .on_set_brightness = pc_mocks_set_brightness,
        .on_user_activity = NULL,
    };
    shell_ui_init(&ui_cfg);
    (void)app_manager_register(app_example_get_desc());
    shell_ui_refresh_launcher();
    pc_mocks_init(disp);

    if (smoke_test) {
        int rc = run_smoke_test(disp, zoom);
        pc_display_deinit();
        return rc;
    }

    print_help(zoom);
    (void)lv_timer_create(sim_timer_cb, 30, NULL);

    while (pc_display_pump_events()) {
        uint32_t wait_ms = lv_timer_handler();
        if (wait_ms > 16) {
            wait_ms = 16;
        }
        Sleep(wait_ms > 0 ? wait_ms : 1);
    }

    pc_display_deinit();
    return 0;
}
