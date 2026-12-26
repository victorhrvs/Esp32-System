#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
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
        (void)lv_timer_handler();
        Sleep(16);
    }
}

static int run_smoke_test(void)
{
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
    printf("H ou Esc = Home (Launcher) | R = Rotacionar 90/270 | T = Gatilho Exemplo\n");
    printf("===============================================================\n");
    fflush(stdout);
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

    lv_init();
    lv_display_t *disp = lv_windows_create_display(
        L"ESP32-S3 Modular System (320x172)",
        320,
        172,
        zoom * 100,
        false,
        true);
    if (disp == NULL) {
        fprintf(stderr, "Falha ao criar janela LVGL Windows.\n");
        return 1;
    }

    s_hwnd = lv_windows_get_display_window_handle(disp);
    (void)lv_windows_acquire_pointer_indev(disp);
    (void)lv_windows_acquire_keypad_indev(disp);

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
        return run_smoke_test();
    }

    print_help(zoom);
    (void)lv_timer_create(sim_timer_cb, 30, NULL);

    while (IsWindow(s_hwnd)) {
        uint32_t wait_ms = lv_timer_handler();
        if (wait_ms > 16) {
            wait_ms = 16;
        }
        Sleep(wait_ms > 0 ? wait_ms : 1);
    }

    return 0;
}
