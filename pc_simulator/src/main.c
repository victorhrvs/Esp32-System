#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "pc_display.h"
#include "pc_mem_tracker.h"
#include "pc_mocks.h"
#include "shell_ui.h"
#include "app_manager.h"
#include "app_example.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "system_hal.h"

static HWND s_hwnd = NULL;
static bool s_key_prev[256] = {0};

static const app_desc_t *s_last_app = NULL;
static shell_subscreen_t s_last_sub = SHELL_SUBSCREEN_NONE;
static bool s_last_ble = false;
static bool s_last_wifi = false;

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

    const app_desc_t *cur_app = app_manager_get_active();
    shell_subscreen_t cur_sub = shell_ui_get_top_subscreen();
    bool cur_ble = ble_service_is_active();
    bool cur_wifi = wifi_service_is_active();

    if (cur_app != s_last_app || cur_sub != s_last_sub ||
        cur_ble != s_last_ble || cur_wifi != s_last_wifi) {
        s_last_app = cur_app;
        s_last_sub = cur_sub;
        s_last_ble = cur_ble;
        s_last_wifi = cur_wifi;

        char tag[64];
        snprintf(tag, sizeof(tag), "app=%s sub=%d ble=%d wifi=%d",
                 (cur_app != NULL && cur_app->id != NULL) ? cur_app->id : "launcher",
                 (int)cur_sub, cur_ble ? 1 : 0, cur_wifi ? 1 : 0);
        pc_mem_log_snapshot(tag, cur_ble, cur_wifi);
    }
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
    /* Memory tracker unit & boundary checks (<=16KB internal, >16KB PSRAM, realloc migration, soft limit) */
    pc_mem_stats_t m0;
    pc_mem_stats_t m1;
    pc_mem_get_stats(&m0, false, false);
    pc_mem_free(NULL);
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes ||
        m1.psram_used_bytes != m0.psram_used_bytes ||
        m1.active_allocs != m0.active_allocs) {
        fprintf(stderr, "FAIL: pc_mem_free(NULL) modified stats\n");
        return 1;
    }

    void *p_int = pc_mem_malloc(PC_MEM_SPIRAM_THRESHOLD_BYTES);
    if (p_int == NULL) {
        fprintf(stderr, "FAIL: pc_mem_malloc(16384) returned NULL\n");
        return 1;
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes + PC_MEM_SPIRAM_THRESHOLD_BYTES ||
        m1.psram_used_bytes != m0.psram_used_bytes) {
        fprintf(stderr, "FAIL: 16384 B allocation should be accounted in internal RAM only\n");
        pc_mem_free(p_int);
        return 1;
    }

    void *p_ps = pc_mem_malloc(PC_MEM_SPIRAM_THRESHOLD_BYTES + 1U);
    if (p_ps == NULL) {
        fprintf(stderr, "FAIL: pc_mem_malloc(16385) returned NULL\n");
        pc_mem_free(p_int);
        return 1;
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.psram_used_bytes != m0.psram_used_bytes + PC_MEM_SPIRAM_THRESHOLD_BYTES + 1U ||
        m1.internal_used_bytes != m0.internal_used_bytes + PC_MEM_SPIRAM_THRESHOLD_BYTES) {
        fprintf(stderr, "FAIL: 16385 B allocation should be accounted in PSRAM only\n");
        pc_mem_free(p_ps);
        pc_mem_free(p_int);
        return 1;
    }
    pc_mem_free(p_ps);

    void *p_mig = pc_mem_realloc(p_int, 20000U);
    if (p_mig == NULL) {
        fprintf(stderr, "FAIL: pc_mem_realloc to 20000 B returned NULL\n");
        pc_mem_free(p_int);
        return 1;
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes ||
        m1.psram_used_bytes != m0.psram_used_bytes + 20000U) {
        fprintf(stderr, "FAIL: realloc 16384->20000 did not migrate to PSRAM\n");
        pc_mem_free(p_mig);
        return 1;
    }

    void *p_back = pc_mem_realloc(p_mig, 1024U);
    if (p_back == NULL) {
        fprintf(stderr, "FAIL: pc_mem_realloc to 1024 B returned NULL\n");
        pc_mem_free(p_mig);
        return 1;
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes + 1024U ||
        m1.psram_used_bytes != m0.psram_used_bytes) {
        fprintf(stderr, "FAIL: realloc 20000->1024 did not migrate back to internal RAM\n");
        pc_mem_free(p_back);
        return 1;
    }
    pc_mem_free(p_back);

    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes ||
        m1.psram_used_bytes != m0.psram_used_bytes ||
        m1.active_allocs != m0.active_allocs) {
        fprintf(stderr, "FAIL: memory stats not restored after freeing boundary test blocks\n");
        return 1;
    }

    /* Soft limit check: 21 * 16384 B = 344064 B (> 320 KB) must clamp free to 0 without returning NULL */
    void *sl_blocks[21] = {0};
    for (int i = 0; i < 21; i++) {
        sl_blocks[i] = pc_mem_malloc(PC_MEM_SPIRAM_THRESHOLD_BYTES);
        if (sl_blocks[i] == NULL) {
            fprintf(stderr, "FAIL: soft limit returned NULL at block %d\n", i);
            for (int j = 0; j < i; j++) {
                pc_mem_free(sl_blocks[j]);
            }
            return 1;
        }
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_free_bytes != 0) {
        fprintf(stderr, "FAIL: soft limit should clamp internal_free_bytes to 0, got %llu\n",
                (unsigned long long)m1.internal_free_bytes);
        for (int i = 0; i < 21; i++) {
            pc_mem_free(sl_blocks[i]);
        }
        return 1;
    }
    for (int i = 0; i < 21; i++) {
        pc_mem_free(sl_blocks[i]);
    }
    pc_mem_get_stats(&m1, false, false);
    if (m1.internal_used_bytes != m0.internal_used_bytes ||
        m1.psram_used_bytes != m0.psram_used_bytes ||
        m1.active_allocs != m0.active_allocs) {
        fprintf(stderr, "FAIL: memory stats not restored after soft limit test\n");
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

    system_hal_info_t info_before;
    if (!system_hal_get_info(&info_before)) {
        fprintf(stderr, "FAIL: system_hal_get_info failed before BLE scan\n");
        return 1;
    }

    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    run_frames(4);
    if (!ble_service_is_active()) {
        fprintf(stderr, "FAIL: BLE should be acquired on scan screen\n");
        return 1;
    }

    system_hal_info_t info_ble;
    if (!system_hal_get_info(&info_ble)) {
        fprintf(stderr, "FAIL: system_hal_get_info failed during BLE scan\n");
        return 1;
    }
    pc_mem_stats_t st_ble_off;
    pc_mem_stats_t st_ble_on;
    pc_mem_get_stats(&st_ble_off, false, false);
    pc_mem_get_stats(&st_ble_on, true, false);
    if (info_ble.ram_total_bytes != PC_MEM_INTERNAL_TOTAL_BYTES ||
        info_ble.psram_total_bytes != PC_MEM_PSRAM_TOTAL_BYTES) {
        fprintf(stderr, "FAIL: unexpected HAL memory totals (ram=%u psram=%u)\n",
                (unsigned)info_ble.ram_total_bytes,
                (unsigned)info_ble.psram_total_bytes);
        return 1;
    }
    if (st_ble_on.radio_reserve_bytes != PC_MEM_BLE_RESERVE_BYTES ||
        info_ble.ram_free_bytes != (uint32_t)st_ble_on.internal_free_bytes ||
        st_ble_off.internal_free_bytes != st_ble_on.internal_free_bytes + PC_MEM_BLE_RESERVE_BYTES) {
        fprintf(stderr,
                "FAIL: BLE reserve mismatch (hal_free=%u on_free=%llu off_free=%llu reserve=%llu)\n",
                (unsigned)info_ble.ram_free_bytes,
                (unsigned long long)st_ble_on.internal_free_bytes,
                (unsigned long long)st_ble_off.internal_free_bytes,
                (unsigned long long)st_ble_on.radio_reserve_bytes);
        return 1;
    }
    if (info_before.ram_free_bytes <= info_ble.ram_free_bytes) {
        fprintf(stderr, "FAIL: opening BLE scan should lower ram_free (before=%u ble=%u)\n",
                (unsigned)info_before.ram_free_bytes,
                (unsigned)info_ble.ram_free_bytes);
        return 1;
    }

    /* Swipe right pops BLE -> Settings */
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(3);
    if (ble_service_is_active()) {
        fprintf(stderr, "FAIL: BLE should be released after closing scan screen\n");
        return 1;
    }
    system_hal_info_t info_after_ble;
    pc_mem_stats_t st_after_ble;
    pc_mem_get_stats(&st_after_ble, ble_service_is_active(), wifi_service_is_active());
    if (!system_hal_get_info(&info_after_ble) ||
        st_after_ble.radio_reserve_bytes != 0 ||
        info_after_ble.ram_free_bytes != (uint32_t)st_after_ble.internal_free_bytes ||
        info_after_ble.ram_free_bytes <= info_ble.ram_free_bytes) {
        fprintf(stderr, "FAIL: closing BLE scan should release BLE reserve (ble=%u after=%u reserve=%llu)\n",
                (unsigned)info_ble.ram_free_bytes,
                (unsigned)info_after_ble.ram_free_bytes,
                (unsigned long long)st_after_ble.radio_reserve_bytes);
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

    /* 7. Post-warmup full cycle leak check */
    pc_mem_stats_t mem_base;
    pc_mem_get_stats(&mem_base, false, false);

    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(4);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    run_frames(4);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    run_frames(4);
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(3);

    if (!shell_ui_open_app("app_example")) {
        fprintf(stderr, "FAIL: cycle 2 failed opening app_example\n");
        return 1;
    }
    run_frames(4);
    app_manager_tick(1000);
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(4);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(4);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(3);
    shell_ui_handle_home_button();
    run_frames(4);

    pc_mem_stats_t mem_after;
    pc_mem_get_stats(&mem_after, false, false);
    if (mem_after.internal_used_bytes != mem_base.internal_used_bytes ||
        mem_after.psram_used_bytes != mem_base.psram_used_bytes ||
        mem_after.active_allocs != mem_base.active_allocs) {
        fprintf(stderr,
                "FAIL: memory leak detected across full cycle! base(int=%llu psram=%llu allocs=%llu) vs after(int=%llu psram=%llu allocs=%llu)\n",
                (unsigned long long)mem_base.internal_used_bytes,
                (unsigned long long)mem_base.psram_used_bytes,
                (unsigned long long)mem_base.active_allocs,
                (unsigned long long)mem_after.internal_used_bytes,
                (unsigned long long)mem_after.psram_used_bytes,
                (unsigned long long)mem_after.active_allocs);
        return 1;
    }
    pc_mem_log_snapshot("smoke_leak_check_ok", false, false);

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
    s_last_app = app_manager_get_active();
    s_last_sub = shell_ui_get_top_subscreen();
    s_last_ble = ble_service_is_active();
    s_last_wifi = wifi_service_is_active();
    pc_mem_log_snapshot("boot", s_last_ble, s_last_wifi);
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
