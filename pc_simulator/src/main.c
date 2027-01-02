#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "pc_display.h"
#include "pc_hid_input.h"
#include "pc_mem_tracker.h"
#include "pc_mocks.h"
#include "pc_ble_bridge.h"
#include "shell_ui.h"
#include "ui_theme.h"
#include "launcher_screen.h"
#include "hid_input.h"
#include "app_manager.h"
#include "app_clock.h"
#include "clock_storage.h"
#include "app_obd2.h"
#include "obd_reader.h"
#include "app_trackpad.h"
#include "trackpad_storage.h"
#include "app_twitch.h"
#include "twitch_storage.h"
#include "app_youtube.h"
#include "youtube_storage.h"
#include "phone_sync.h"
#include "system_info_screen.h"
#include "ui_keyboard.h"
#include "wifi_config_screen.h"
#include "system_config_storage.h"
#include "auto_rotate.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "ota_service.h"
#include "ota_github.h"
#include "system_hal.h"

static HWND s_hwnd = NULL;

static const app_desc_t *s_last_app = NULL;
static shell_subscreen_t s_last_sub = SHELL_SUBSCREEN_NONE;
static bool s_last_ble = false;
static bool s_last_wifi = false;
static bool s_bridge_obd_active = false;
static uint32_t s_bridge_last_obd_ms = 0U;

static void sim_timer_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t now_ms = lv_tick_get();
    pc_hid_input_poll(s_hwnd);
    pc_ble_bridge_poll(now_ms);
    pc_ble_bridge_tick_local_gps(now_ms);

    if (pc_ble_bridge_is_open()) {
        bool obd_now = app_obd2_is_running();
        if (obd_now != s_bridge_obd_active) {
            s_bridge_obd_active = obd_now;
            (void)pc_ble_bridge_send_cmd(obd_now ? "sim off" : "sim on");
            s_bridge_last_obd_ms = now_ms;
        }
        if (obd_now && phone_sync_is_connected() &&
            (uint32_t)(now_ms - s_bridge_last_obd_ms) >= 1000U) {
            s_bridge_last_obd_ms = now_ms;
            char csv[96];
            if (obd_reader_format_phone_csv(csv, sizeof(csv)) > 0) {
                (void)pc_ble_bridge_send_obd_csv(csv);
            }
        }
    }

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

typedef struct {
    bool pressed;
    int32_t x;
    int32_t y;
} sim_ptr_state_t;

static sim_ptr_state_t s_sim_ptr = {0};

static void sim_ptr_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->state = s_sim_ptr.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point.x = s_sim_ptr.x;
    data->point.y = s_sim_ptr.y;
}

static void sim_ptr_step(lv_indev_t *indev, bool pressed, int32_t x, int32_t y, int frames)
{
    s_sim_ptr.pressed = pressed;
    s_sim_ptr.x = x;
    s_sim_ptr.y = y;
    for (int i = 0; i < frames; i++) {
        lv_indev_read(indev);
        (void)pc_display_pump_events();
        (void)lv_timer_handler();
        Sleep(16);
    }
}

static void sim_ptr_drag(lv_indev_t *indev, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int steps)
{
    sim_ptr_step(indev, true, x0, y0, 2);
    for (int i = 1; i <= steps; i++) {
        int32_t x = x0 + ((x1 - x0) * i) / steps;
        int32_t y = y0 + ((y1 - y0) * i) / steps;
        sim_ptr_step(indev, true, x, y, 2);
    }
    sim_ptr_step(indev, false, x1, y1, 2);
}

static void send_hid_key(hid_action_t action)
{
    hid_event_t ev = {
        .action = action,
        .source = HID_SRC_KEYBOARD,
        .pressed = true,
        .is_repeat = false,
        .timestamp_ms = lv_tick_get(),
    };
    shell_ui_handle_hid_event(&ev);
}

static bool s_mt_override_active = false;
static app_multitouch_state_t s_mt_override = {0};
static int s_trk_send_cnt = 0;
static int8_t s_trk_last_dx = 0;
static int8_t s_trk_last_dy = 0;
static int8_t s_trk_last_wh = 0;
static uint8_t s_trk_last_btns = 0;

static void trk_send_hook(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel)
{
    s_trk_send_cnt++;
    s_trk_last_btns = buttons;
    s_trk_last_dx = dx;
    s_trk_last_dy = dy;
    s_trk_last_wh = wheel;
}

static void pc_cb_set_orientation(app_orientation_t orient)
{
    if (orient == APP_ORIENTATION_PORTRAIT_0) {
        (void)pc_display_set_rotation_deg(0U);
    } else if (orient == APP_ORIENTATION_PORTRAIT_180) {
        (void)pc_display_set_rotation_deg(180U);
    } else if (orient == APP_ORIENTATION_LANDSCAPE) {
        (void)pc_display_set_rotation_deg(90U);
    } else {
        (void)pc_display_set_rotation_deg(pc_mocks_get_rotation());
    }
}

static bool pc_cb_get_multitouch(app_multitouch_state_t *out)
{
    if (out == NULL) {
        return false;
    }
    if (s_mt_override_active) {
        *out = s_mt_override;
        s_mt_override.sim_wheel = 0;
        return true;
    }
    return pc_display_get_multitouch(out);
}

typedef struct {
    int calls;
    bool confirmed;
    char text[128];
} kbd_test_res_t;

static void kbd_test_cb(bool confirmed, const char *text, void *user_data)
{
    kbd_test_res_t *r = (kbd_test_res_t *)user_data;
    r->calls++;
    r->confirmed = confirmed;
    snprintf(r->text, sizeof(r->text), "%s", text != NULL ? text : "");
}

static void send_gp_key(hid_action_t action)
{
    hid_event_t ev = {
        .action = action,
        .source = HID_SRC_GAMEPAD,
        .pressed = true,
        .is_repeat = false,
        .timestamp_ms = lv_tick_get(),
    };
    shell_ui_handle_hid_event(&ev);
}

static int run_twitch_e2e_test(void)
{
    twitch_storage_reset_for_test();
    shell_ui_handle_home_button();
    run_frames(2);

    if (!shell_ui_open_app("app_twitch") || !app_twitch_is_running()) {
        fprintf(stderr, "FAIL: app_twitch failed to open\n");
        return 1;
    }
    if (wifi_service_get_refcount() != 1) {
        fprintf(stderr, "FAIL: app_twitch expected wifi refcount=1 got %d\n",
                wifi_service_get_refcount());
        return 1;
    }
    run_frames(4);

    /* Vai para Pag. 2 (Chat Ao Vivo) e injeta 30 mensagens (incluindo acentos PT-BR) para provar teto de 24 */
    shell_ui_goto_col(2);
    run_frames(2);
    for (int i = 0; i < 30; i++) {
        char line[180];
        snprintf(line, sizeof(line),
                 "@color=#9146FF;display-name=Ação%d :u%d!u@tmi.twitch.tv PRIVMSG #gaules :Olá çÇ áàãâéèêíìóòôõúù %d",
                 i, i, i);
        if (!app_twitch_inject_mock_irc_line(line)) {
            fprintf(stderr, "FAIL: app_twitch_inject_mock_irc_line failed at %d\n", i);
            return 1;
        }
        if ((i % 8) == 7) {
            run_frames(8);
        }
    }
    run_frames(10);
    if (app_twitch_get_feed_count() != TWITCH_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_twitch feed count expected %d got %d\n",
                TWITCH_MAX_FEED_MSGS, app_twitch_get_feed_count());
        return 1;
    }

    /* Rotacao (0° e 90°) deve preservar as ultimas 24 mensagens no chat ativo */
    pc_mocks_set_rotation(0U);
    run_frames(4);
    if (app_twitch_get_feed_count() != TWITCH_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_twitch lost messages after rotating to portrait (got %d)\n",
                app_twitch_get_feed_count());
        pc_mocks_set_rotation(90U);
        return 1;
    }
    pc_mocks_set_rotation(90U);
    run_frames(4);
    if (app_twitch_get_feed_count() != TWITCH_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_twitch lost messages after rotating back to landscape (got %d)\n",
                app_twitch_get_feed_count());
        return 1;
    }

    /* Config. Twitch: cicla Tamanho da fonte (MEDIUM -> LARGE -> SMALL -> MEDIUM) e valida persistencia */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    if (app_twitch_get_font_size() != TWITCH_FONT_MEDIUM) {
        fprintf(stderr, "FAIL: expected default Twitch font MEDIUM got %d\n",
                (int)app_twitch_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN); /* 0 = Tamanho da fonte */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_twitch_get_font_size() != TWITCH_FONT_LARGE ||
        twitch_storage_load_font_size() != TWITCH_FONT_LARGE) {
        fprintf(stderr, "FAIL: Twitch font expected LARGE got %d\n", (int)app_twitch_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_twitch_get_font_size() != TWITCH_FONT_SMALL ||
        twitch_storage_load_font_size() != TWITCH_FONT_SMALL) {
        fprintf(stderr, "FAIL: Twitch font expected SMALL got %d\n", (int)app_twitch_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_twitch_get_font_size() != TWITCH_FONT_MEDIUM ||
        twitch_storage_load_font_size() != TWITCH_FONT_MEDIUM) {
        fprintf(stderr, "FAIL: Twitch font expected MEDIUM got %d\n", (int)app_twitch_get_font_size());
        return 1;
    }
    shell_ui_pop_subscreen();
    run_frames(2);

    /* Sai do app e valida liberacao completa de Wi-Fi */
    shell_ui_handle_home_button();
    run_frames(4);
    if (app_twitch_is_running() || wifi_service_get_refcount() != 0) {
        fprintf(stderr, "FAIL: exiting app_twitch did not release resources (run=%d wifi_ref=%d)\n",
                (int)app_twitch_is_running(), wifi_service_get_refcount());
        return 1;
    }
    twitch_storage_reset_for_test();
    return 0;
}

static int run_youtube_e2e_test(void)
{
    youtube_storage_reset_for_test();
    shell_ui_handle_home_button();
    run_frames(2);

    if (!shell_ui_open_app("app_youtube") || !app_youtube_is_running()) {
        fprintf(stderr, "FAIL: app_youtube failed to open\n");
        return 1;
    }
    if (wifi_service_get_refcount() != 1) {
        fprintf(stderr, "FAIL: app_youtube expected wifi refcount=1 got %d\n",
                wifi_service_get_refcount());
        return 1;
    }
    run_frames(4);

    /* Vai para Pag. 2 (Chat Ao Vivo) e alimenta JSON InnerTube fragmentado (com isca em responseContext) */
    shell_ui_goto_col(2);
    run_frames(2);
    static const char *const k_hdr =
        "{\"responseContext\":{\"renderers\":[\"liveChatTextMessageRenderer\",\"liveChatPaidMessageRenderer\"]},"
        "\"continuationContents\":{\"liveChatContinuation\":{\"actions\":[";
    if (!app_youtube_inject_mock_json_chunk(k_hdr, strlen(k_hdr))) {
        fprintf(stderr, "FAIL: app_youtube_inject_mock_json_chunk header failed\n");
        return 1;
    }
    for (int i = 0; i < 30; i++) {
        char item[280];
        int n;
        if (i == 0) {
            n = snprintf(item, sizeof(item),
                         "{\"addChatItemAction\":{\"item\":{\"liveChatPaidMessageRenderer\":{"
                         "\"id\":\"p%d\",\"authorName\":{\"simpleText\":\"@Apoiador\"},"
                         "\"purchaseAmountText\":{\"simpleText\":\"R$ 10,00\"},"
                         "\"message\":{\"runs\":[{\"text\":\"A\\u00e7\\u00e3o #0\"}]}}}}}",
                         i);
        } else {
            n = snprintf(item, sizeof(item),
                         ",{\"addChatItemAction\":{\"item\":{\"liveChatTextMessageRenderer\":{"
                         "\"id\":\"m%d\",\"authorName\":{\"simpleText\":\"@User%d\"},"
                         "\"authorBadges\":[{\"liveChatAuthorBadgeRenderer\":{\"icon\":{\"iconType\":\"%s\"}}}],"
                         "\"message\":{\"runs\":[{\"text\":\"Ol\\u00e1 çÇ áéíóú %d\"}]}}}}}",
                         i, i, (i % 5 == 0) ? "MODERATOR" : "NORMAL", i);
        }
        /* Divide cada item em 2 fragmentos arbitrarios para validar streaming */
        size_t half = (size_t)n / 2U;
        if (!app_youtube_inject_mock_json_chunk(item, half) ||
            !app_youtube_inject_mock_json_chunk(item + half, (size_t)n - half)) {
            fprintf(stderr, "FAIL: app_youtube_inject_mock_json_chunk failed at %d\n", i);
            return 1;
        }
        if ((i % 8) == 7) {
            run_frames(8);
        }
    }
    static const char *const k_ftr = "]}}}";
    (void)app_youtube_inject_mock_json_chunk(k_ftr, strlen(k_ftr));
    run_frames(10);
    if (app_youtube_get_feed_count() != YT_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_youtube feed count expected %d got %d\n",
                YT_MAX_FEED_MSGS, app_youtube_get_feed_count());
        return 1;
    }

    /* Rotacao (0° e 90°) deve preservar as ultimas 24 mensagens no chat ativo */
    pc_mocks_set_rotation(0U);
    run_frames(4);
    if (app_youtube_get_feed_count() != YT_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_youtube lost messages after rotating to portrait (got %d)\n",
                app_youtube_get_feed_count());
        pc_mocks_set_rotation(90U);
        return 1;
    }
    pc_mocks_set_rotation(90U);
    run_frames(4);
    if (app_youtube_get_feed_count() != YT_MAX_FEED_MSGS) {
        fprintf(stderr, "FAIL: app_youtube lost messages after rotating back to landscape (got %d)\n",
                app_youtube_get_feed_count());
        return 1;
    }

    /* Config. YouTube: cicla Tamanho da fonte (MEDIUM -> LARGE -> SMALL -> MEDIUM) e valida persistencia */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    if (app_youtube_get_font_size() != YT_FONT_MEDIUM) {
        fprintf(stderr, "FAIL: expected default YouTube font MEDIUM got %d\n",
                (int)app_youtube_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN); /* 0 = Tamanho da fonte */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_youtube_get_font_size() != YT_FONT_LARGE ||
        youtube_storage_load_font_size() != YT_FONT_LARGE) {
        fprintf(stderr, "FAIL: YouTube font expected LARGE got %d\n", (int)app_youtube_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_youtube_get_font_size() != YT_FONT_SMALL ||
        youtube_storage_load_font_size() != YT_FONT_SMALL) {
        fprintf(stderr, "FAIL: YouTube font expected SMALL got %d\n", (int)app_youtube_get_font_size());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_youtube_get_font_size() != YT_FONT_MEDIUM ||
        youtube_storage_load_font_size() != YT_FONT_MEDIUM) {
        fprintf(stderr, "FAIL: YouTube font expected MEDIUM got %d\n", (int)app_youtube_get_font_size());
        return 1;
    }
    shell_ui_pop_subscreen();
    run_frames(2);

    /* Sai do app e valida liberacao completa de Wi-Fi */
    shell_ui_handle_home_button();
    run_frames(4);
    if (app_youtube_is_running() || wifi_service_get_refcount() != 0) {
        fprintf(stderr, "FAIL: exiting app_youtube did not release resources (run=%d wifi_ref=%d)\n",
                (int)app_youtube_is_running(), wifi_service_get_refcount());
        return 1;
    }
    youtube_storage_reset_for_test();
    return 0;
}

static int run_rotation_screen_e2e_test(void)
{
    uint8_t orig_b = pc_mocks_get_brightness();
    pc_mocks_set_has_rotation_sensor(true);
    pc_mocks_set_auto_rotation(false);
    pc_mocks_set_rotation(90U);
    (void)system_config_save_screen_timeout_s(30U);
    (void)system_config_save_pre_dim(true);
    (void)system_config_save_sleep_mode(0U);
    (void)system_config_save_status_bat_pct(true);
    (void)system_config_save_status_hide_inactive(false);
    shell_ui_handle_home_button();
    run_frames(2);

    /* 1. Com sensor: Configuracoes -> index 2 (Tela e Rotacao) logo abaixo de Config. Bluetooth */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    run_frames(2);
    for (int i = 0; i < 3; i++) {
        send_hid_key(HID_ACTION_DOWN);
    }
    run_frames(1);
    if (shell_ui_get_focus_index() != 2) {
        fprintf(stderr, "FAIL: expected Tela e Rotacao at index 2 in Settings, got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    /* 0=Brilho(slider), 1=Tema, 2=Tempo, 3=Pre-dim, 4=Sleep, 5=Auto-rot, 6=Rotacionar, 7=%bat, 8=Ocultar */
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ROTATION ||
        shell_ui_get_focus_count() != 9) {
        fprintf(stderr, "FAIL: Tela e Rotacao (with sensor) expected 9 focus items, got top=%d cnt=%d\n",
                (int)shell_ui_get_top_subscreen(), shell_ui_get_focus_count());
        return 1;
    }

    /* Ajusta Brilho via HID (index 0: ENTER edita, RIGHT sobe +5, ENTER salva em NVS) */
    pc_mocks_set_brightness(50U, true);
    send_hid_key(HID_ACTION_DOWN); /* 0 = Brilho slider */
    send_hid_key(HID_ACTION_ENTER);
    send_hid_key(HID_ACTION_RIGHT);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (pc_mocks_get_brightness() <= 50U || system_config_load_brightness(1U) != pc_mocks_get_brightness()) {
        fprintf(stderr, "FAIL: Tela e Rotacao brightness slider did not update/persist (mem=%u nvs=%u)\n",
                (unsigned)pc_mocks_get_brightness(), (unsigned)system_config_load_brightness(1U));
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    pc_mocks_set_brightness(orig_b, true);

    /* Tema (index 1): abre subtela Temas, alterna para Classico e volta para Grafite Fosco */
    send_hid_key(HID_ACTION_DOWN); /* 1 = Tema */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_THEMES ||
        shell_ui_get_focus_count() != (int)ui_theme_get_count()) {
        fprintf(stderr, "FAIL: Temas subscreen expected count=%u got top=%d cnt=%d\n",
                (unsigned)ui_theme_get_count(), (int)shell_ui_get_top_subscreen(),
                shell_ui_get_focus_count());
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN); /* 0 = Grafite Fosco */
    send_hid_key(HID_ACTION_DOWN); /* 1 = Classico */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    if (ui_theme_get_active_id() != UI_THEME_CLASSIC ||
        system_config_load_theme(UI_THEME_GRAPHITE) != UI_THEME_CLASSIC) {
        fprintf(stderr, "FAIL: switching to Classic theme did not persist\n");
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN); /* 2 = Grafite Escuro */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    if (ui_theme_get_active_id() != UI_THEME_GRAPHITE_DARK ||
        system_config_load_theme(UI_THEME_GRAPHITE) != UI_THEME_GRAPHITE_DARK) {
        fprintf(stderr, "FAIL: switching to Graphite Dark theme did not persist\n");
        return 1;
    }
    send_hid_key(HID_ACTION_UP);   /* 1 = Classico */
    send_hid_key(HID_ACTION_UP);   /* 0 = Grafite Fosco */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    if (ui_theme_get_active_id() != UI_THEME_GRAPHITE ||
        system_config_load_theme(UI_THEME_CLASSIC) != UI_THEME_GRAPHITE) {
        fprintf(stderr, "FAIL: switching back to Graphite theme did not persist\n");
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ROTATION) {
        fprintf(stderr, "FAIL: BACK from Temas did not return to Tela e Rotacao\n");
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN); /* 0 = Brilho */
    send_hid_key(HID_ACTION_DOWN); /* 1 = Tema */

    /* Tempo de tela (index 2): 30 -> 60 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (system_config_load_screen_timeout_s(30U) != 60U) {
        fprintf(stderr, "FAIL: screen timeout expected 60s got %u\n",
                (unsigned)system_config_load_screen_timeout_s(30U));
        return 1;
    }

    /* Pre-escurecer (index 3): true -> false */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (system_config_load_pre_dim(true)) {
        fprintf(stderr, "FAIL: pre_dim switch did not turn OFF\n");
        return 1;
    }

    /* Modo de sono (index 4): 0 -> 1 -> 2 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (system_config_load_sleep_mode(0U) != 1U) {
        fprintf(stderr, "FAIL: sleep mode expected LIGHT (1) got %u\n",
                (unsigned)system_config_load_sleep_mode(0U));
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (system_config_load_sleep_mode(0U) != 2U) {
        fprintf(stderr, "FAIL: sleep mode expected DEEP (2) got %u\n",
                (unsigned)system_config_load_sleep_mode(0U));
        return 1;
    }

    /* Liga Rotacao automatica (index 5) */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (!pc_mocks_get_auto_rotation() || !system_config_load_auto_rotation(false)) {
        fprintf(stderr, "FAIL: Auto-rotation switch did not enable/persist\n");
        return 1;
    }

    /* Rotacao manual (index 6) desliga auto-rotacao e gira 90 -> 180 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (pc_mocks_get_rotation() != 180U || pc_mocks_get_auto_rotation()) {
        fprintf(stderr, "FAIL: manual rotate expected 180 deg and auto-rot OFF (rot=%u auto=%d)\n",
                (unsigned)pc_mocks_get_rotation(), (int)pc_mocks_get_auto_rotation());
        return 1;
    }

    /* Mostrar % bateria (index 7): true -> false */
    for (int i = 0; i < 8; i++) {
        send_hid_key(HID_ACTION_DOWN);
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (system_config_load_status_bat_pct(true)) {
        fprintf(stderr, "FAIL: status_bat_pct switch did not turn OFF\n");
        return 1;
    }

    /* Ocultar icones inativos (index 8): false -> true */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (!system_config_load_status_hide_inactive(false)) {
        fprintf(stderr, "FAIL: status_hide_inactive switch did not turn ON\n");
        return 1;
    }

    /* 2. Sem sensor: deve ocultar o switch (8 itens) */
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    pc_mocks_set_has_rotation_sensor(false);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_ROTATION);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ROTATION ||
        shell_ui_get_focus_count() != 8) {
        fprintf(stderr, "FAIL: Tela e Rotacao (no sensor) expected 8 focus items, got top=%d cnt=%d\n",
                (int)shell_ui_get_top_subscreen(), shell_ui_get_focus_count());
        pc_mocks_set_has_rotation_sensor(true);
        return 1;
    }
    for (int i = 0; i < 6; i++) {
        send_hid_key(HID_ACTION_DOWN); /* 0..5 -> 5 = Rotacionar Tela */
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (pc_mocks_get_rotation() != 270U) {
        fprintf(stderr, "FAIL: no-sensor manual rotate expected 270 deg got %u\n",
                (unsigned)pc_mocks_get_rotation());
        pc_mocks_set_has_rotation_sensor(true);
        return 1;
    }

    /* 3. Valida bateria carregando (mock hibrido -> status bar verde apenas no preenchimento) */
    pc_mocks_set_battery_charging(true);
    launcher_screen_refresh_status();
    run_frames(2);
    pc_mocks_set_battery_charging(false);
    launcher_screen_refresh_status();

    /* Restaura estado inicial */
    pc_mocks_set_has_rotation_sensor(true);
    pc_mocks_set_auto_rotation(false);
    pc_mocks_set_rotation(90U);
    (void)system_config_save_screen_timeout_s(30U);
    (void)system_config_save_pre_dim(true);
    (void)system_config_save_sleep_mode(0U);
    (void)system_config_save_status_bat_pct(true);
    (void)system_config_save_status_hide_inactive(false);
    shell_ui_handle_home_button();
    run_frames(2);
    return 0;
}

static int run_keyboard_and_wifi_e2e_test(lv_display_t *disp)
{
    (void)disp;
    pc_mocks_set_rotation(90U);
    shell_ui_handle_home_button();
    (void)system_config_clear_wifi_networks();
    run_frames(2);

    /* 1. Abrir Configuracoes -> Configurar Wi-Fi (index 0, sem botao voltar) */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    run_frames(2);
    send_hid_key(HID_ACTION_DOWN); /* 0 = Configurar Wi-Fi */
    run_frames(1);
    if (shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: expected Configurar Wi-Fi at index 0 got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_WIFI_CONFIG ||
        !wifi_service_is_active() || wifi_service_get_refcount() != 1) {
        fprintf(stderr, "FAIL: Wi-Fi config screen did not open/acquire Wi-Fi (top=%d act=%d ref=%d)\n",
                (int)shell_ui_get_top_subscreen(),
                (int)wifi_service_is_active(),
                wifi_service_get_refcount());
        return 1;
    }
    if (wifi_config_screen_get_scan_count() != 2) {
        fprintf(stderr, "FAIL: expected 2 mock Wi-Fi scan networks, got %d\n",
                wifi_config_screen_get_scan_count());
        return 1;
    }

    /* 2. Manual add chained keyboard (SSID -> PASSWORD) */
    wifi_config_screen_trigger_manual_add();
    run_frames(2);
    if (!shell_ui_is_keyboard_open()) {
        fprintf(stderr, "FAIL: manual Wi-Fi did not open SSID keyboard\n");
        return 1;
    }
    const char *ssid = "MinhaRede";
    for (size_t i = 0; ssid[i] != '\0'; i++) {
        shell_ui_handle_text_input(ssid[i]);
    }
    shell_ui_handle_text_input('\n');
    run_frames(2);
    if (!shell_ui_is_keyboard_open()) {
        fprintf(stderr, "FAIL: SSID confirm did not chain PASSWORD keyboard\n");
        return 1;
    }
    if (ui_keyboard_is_password_visible()) {
        fprintf(stderr, "FAIL: PASSWORD keyboard should start masked\n");
        return 1;
    }
    ui_keyboard_toggle_password_visibility();
    if (!ui_keyboard_is_password_visible()) {
        fprintf(stderr, "FAIL: toggle password visibility failed\n");
        return 1;
    }
    const char *pass = "Segredo123";
    for (size_t i = 0; pass[i] != '\0'; i++) {
        shell_ui_handle_text_input(pass[i]);
    }
    shell_ui_handle_text_input('\n');
    run_frames(2);
    if (shell_ui_is_keyboard_open()) {
        fprintf(stderr, "FAIL: PASSWORD confirm did not close keyboard\n");
        return 1;
    }
    system_wifi_network_t nets[SYSTEM_CONFIG_MAX_WIFI_NETWORKS];
    int n = system_config_load_wifi_networks(nets, SYSTEM_CONFIG_MAX_WIFI_NETWORKS);
    if (n != 1 || strcmp(nets[0].ssid, "MinhaRede") != 0 || strcmp(nets[0].password, "Segredo123") != 0) {
        fprintf(stderr, "FAIL: manual Wi-Fi save mismatch (n=%d ssid=%s)\n", n, n > 0 ? nets[0].ssid : "");
        return 1;
    }
    wifi_config_screen_trigger_test_network("MinhaRede", "Segredo123");
    run_frames(2);

    /* 3. Teclado TEXT: digitacao + Backspace + Enter / Esc cancel */
    kbd_test_res_t res = {0};
    ui_keyboard_opts_t opts_text = {
        .title = "Teste",
        .placeholder = "Digite",
        .mode = UI_KBD_MODE_TEXT,
        .max_len = 24,
        .allow_empty = false,
    };
    if (!shell_ui_show_keyboard(&opts_text, kbd_test_cb, &res)) {
        fprintf(stderr, "FAIL: could not open TEXT keyboard\n");
        return 1;
    }
    shell_ui_handle_text_input('A');
    shell_ui_handle_text_input('B');
    shell_ui_handle_text_input('x');
    shell_ui_handle_text_input('\b');
    shell_ui_handle_text_input('C');
    shell_ui_handle_text_input('\n');
    if (res.calls != 1 || !res.confirmed || strcmp(res.text, "ABC") != 0) {
        fprintf(stderr, "FAIL: TEXT keyboard result unexpected (calls=%d ok=%d txt='%s')\n",
                res.calls, (int)res.confirmed, res.text);
        return 1;
    }

    memset(&res, 0, sizeof(res));
    (void)shell_ui_show_keyboard(&opts_text, kbd_test_cb, &res);
    shell_ui_handle_text_input('Z');
    shell_ui_handle_text_input((char)0x1B);
    if (res.calls != 1 || res.confirmed) {
        fprintf(stderr, "FAIL: TEXT keyboard ESC should cancel\n");
        return 1;
    }

    /* 4. Teclado NUMBER: rejeita 'a', aceita '-12.5' */
    memset(&res, 0, sizeof(res));
    ui_keyboard_opts_t opts_num = {
        .title = "Numero",
        .mode = UI_KBD_MODE_NUMBER,
        .max_len = 16,
        .allow_empty = false,
    };
    (void)shell_ui_show_keyboard(&opts_num, kbd_test_cb, &res);
    const char *num_in = "a-12.5z";
    for (size_t i = 0; num_in[i] != '\0'; i++) {
        shell_ui_handle_text_input(num_in[i]);
    }
    shell_ui_handle_text_input('\n');
    if (!res.confirmed || strcmp(res.text, "-12.5") != 0) {
        fprintf(stderr, "FAIL: NUMBER keyboard filter failed (txt='%s')\n", res.text);
        return 1;
    }

    /* 5. Teclado HEX_MAC: rejeita 'g', uppercase automatico */
    memset(&res, 0, sizeof(res));
    ui_keyboard_opts_t opts_hex = {
        .title = "MAC",
        .mode = UI_KBD_MODE_HEX_MAC,
        .max_len = 17,
        .allow_empty = false,
    };
    (void)shell_ui_show_keyboard(&opts_hex, kbd_test_cb, &res);
    const char *hex_in = "aa:1bg";
    for (size_t i = 0; hex_in[i] != '\0'; i++) {
        shell_ui_handle_text_input(hex_in[i]);
    }
    shell_ui_handle_text_input('\n');
    if (!res.confirmed || strcmp(res.text, "AA:1B") != 0) {
        fprintf(stderr, "FAIL: HEX_MAC keyboard filter/upper failed (txt='%s')\n", res.text);
        return 1;
    }

    /* 6. Gamepad na matriz virtual (DOWN ativa foco na tecla 0='q', RIGHT='w', ENTER digita, BACK cancela) */
    memset(&res, 0, sizeof(res));
    (void)shell_ui_show_keyboard(&opts_text, kbd_test_cb, &res);
    run_frames(2);
    send_gp_key(HID_ACTION_DOWN);
    send_gp_key(HID_ACTION_RIGHT);
    send_gp_key(HID_ACTION_ENTER);
    run_frames(1);
    if (strcmp(ui_keyboard_get_text(), "w") != 0) {
        fprintf(stderr, "FAIL: Gamepad virtual key press expected 'w' got '%s'\n",
                ui_keyboard_get_text());
        return 1;
    }
    send_gp_key(HID_ACTION_BACK);
    if (shell_ui_is_keyboard_open() || res.confirmed) {
        fprintf(stderr, "FAIL: Gamepad BACK should cancel/close keyboard immediately\n");
        return 1;
    }

    /* 6b. Feedback visual de toque: sem repeticao em letras, deslize entre teclas, cancela fora e repeat so no Backspace */
    memset(&res, 0, sizeof(res));
    (void)shell_ui_show_keyboard(&opts_text, kbd_test_cb, &res);
    run_frames(2);
    lv_indev_t *kbd_ptr = lv_indev_create();
    lv_indev_set_type(kbd_ptr, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(kbd_ptr, sim_ptr_read_cb);

    /* Segurar 'q' por ~560 ms (> long_press_time 400 ms) -> preview 'q', NAO pode repetir/digitar */
    sim_ptr_step(kbd_ptr, true, 20, 54, 35);
    if (!ui_keyboard_is_preview_visible() ||
        strcmp(ui_keyboard_get_preview_text(), "q") != 0 ||
        strcmp(ui_keyboard_get_text(), "") != 0) {
        fprintf(stderr, "FAIL: keyboard hold on 'q' unexpected (vis=%d prev='%s' txt='%s')\n",
                (int)ui_keyboard_is_preview_visible(),
                ui_keyboard_get_preview_text(),
                ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    /* Deslizar com o dedo pressionado: 'q' -> 'w' -> 'e' e soltar em 'e' -> digita 'e' */
    sim_ptr_step(kbd_ptr, true, 52, 54, 2);
    if (!ui_keyboard_is_preview_visible() ||
        strcmp(ui_keyboard_get_preview_text(), "w") != 0 ||
        strcmp(ui_keyboard_get_text(), "") != 0) {
        fprintf(stderr, "FAIL: keyboard slide to 'w' failed (vis=%d prev='%s' txt='%s')\n",
                (int)ui_keyboard_is_preview_visible(),
                ui_keyboard_get_preview_text(),
                ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    sim_ptr_step(kbd_ptr, true, 84, 54, 2);
    if (!ui_keyboard_is_preview_visible() ||
        strcmp(ui_keyboard_get_preview_text(), "e") != 0 ||
        strcmp(ui_keyboard_get_text(), "") != 0) {
        fprintf(stderr, "FAIL: keyboard slide to 'e' failed (vis=%d prev='%s' txt='%s')\n",
                (int)ui_keyboard_is_preview_visible(),
                ui_keyboard_get_preview_text(),
                ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    sim_ptr_step(kbd_ptr, false, 84, 54, 2);
    if (ui_keyboard_is_preview_visible() || strcmp(ui_keyboard_get_text(), "e") != 0) {
        fprintf(stderr, "FAIL: keyboard release on 'e' failed (vis=%d txt='%s')\n",
                (int)ui_keyboard_is_preview_visible(), ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    /* Deslizar para fora da matriz (barra superior) e soltar -> cancela digitacao */
    sim_ptr_step(kbd_ptr, true, 20, 54, 2);
    sim_ptr_step(kbd_ptr, true, 160, 16, 2);
    if (ui_keyboard_is_preview_visible()) {
        fprintf(stderr, "FAIL: keyboard slide outside matrix kept preview visible\n");
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    sim_ptr_step(kbd_ptr, false, 160, 16, 2);
    if (strcmp(ui_keyboard_get_text(), "e") != 0) {
        fprintf(stderr, "FAIL: keyboard slide outside matrix typed char (txt='%s')\n",
                ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    /* Segurar Backspace -> DEVE repetir e apagar multiplos caracteres */
    shell_ui_handle_text_input('a');
    shell_ui_handle_text_input('b');
    shell_ui_handle_text_input('c');
    shell_ui_handle_text_input('d');
    sim_ptr_step(kbd_ptr, true, 290, 119, 55);
    sim_ptr_step(kbd_ptr, false, 290, 119, 2);
    if (strlen(ui_keyboard_get_text()) > 3U) {
        fprintf(stderr, "FAIL: keyboard Backspace hold did not repeat (txt='%s')\n",
                ui_keyboard_get_text());
        lv_indev_delete(kbd_ptr);
        shell_ui_close_keyboard();
        return 1;
    }
    lv_indev_delete(kbd_ptr);
    shell_ui_close_keyboard();
    run_frames(2);

    /* 7. Modo Vertical (0 deg, 172x320): TEXT rotaciona para 320x172 e restaura; NUMBER fica 172x320 */
    pc_mocks_set_rotation(0U);
    run_frames(3);
    int lw = 0, lh = 0;
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320) {
        fprintf(stderr, "FAIL: expected portrait 172x320 got %dx%d\n", lw, lh);
        return 1;
    }
    memset(&res, 0, sizeof(res));
    (void)shell_ui_show_keyboard(&opts_text, kbd_test_cb, &res);
    run_frames(2);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 320 || lh != 172) {
        fprintf(stderr, "FAIL: TEXT keyboard in portrait did not auto-rotate to 320x172 (got %dx%d)\n", lw, lh);
        return 1;
    }
    shell_ui_close_keyboard();
    run_frames(2);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320 || shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_WIFI_CONFIG) {
        fprintf(stderr, "FAIL: closing TEXT keyboard did not restore 172x320 & Wi-Fi subscreen (%dx%d top=%d)\n",
                lw, lh, (int)shell_ui_get_top_subscreen());
        return 1;
    }
    (void)shell_ui_show_keyboard(&opts_num, kbd_test_cb, &res);
    run_frames(2);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320) {
        fprintf(stderr, "FAIL: NUMBER keyboard should stay portrait 172x320 (got %dx%d)\n", lw, lh);
        return 1;
    }
    shell_ui_close_keyboard();
    run_frames(2);

    /* Cleanup: sair do Wi-Fi libera radio e limpa NVS de teste */
    (void)system_config_clear_wifi_networks();
    shell_ui_handle_home_button();
    pc_mocks_set_rotation(90U);
    run_frames(3);
    if (wifi_service_is_active() || wifi_service_get_refcount() != 0) {
        fprintf(stderr, "FAIL: exiting Wi-Fi config must release wifi_service (act=%d ref=%d)\n",
                (int)wifi_service_is_active(), wifi_service_get_refcount());
        return 1;
    }
    return 0;
}

static int run_trackpad_e2e_test(void)
{
    trackpad_storage_reset_for_test();
    s_trk_send_cnt = 0;
    s_trk_last_dx = 0;
    s_trk_last_dy = 0;
    s_trk_last_wh = 0;
    s_trk_last_btns = 0;
    ble_service_set_hid_mouse_send_hook(trk_send_hook);

    /* 1. phone_sync ativo antes -> pausado ao abrir Trackpad */
    if (!phone_sync_acquire()) {
        fprintf(stderr, "FAIL: phone_sync_acquire failed before Trackpad test\n");
        return 1;
    }
    if (!ble_service_is_phone_server_enabled() || !ble_service_is_active()) {
        fprintf(stderr, "FAIL: phone_sync should be active before Trackpad test\n");
        phone_sync_release();
        return 1;
    }

    if (!shell_ui_open_app("app_trackpad")) {
        fprintf(stderr, "FAIL: failed opening app_trackpad\n");
        phone_sync_release();
        return 1;
    }
    run_frames(3);
    if (!app_trackpad_is_running() || !ble_service_hid_mouse_is_active() ||
        ble_service_is_phone_server_enabled()) {
        fprintf(stderr, "FAIL: app_trackpad must start exclusive HID mouse and pause phone_sync\n");
        return 1;
    }
    ble_service_mock_set_hid_mouse_state(BLE_HID_MOUSE_CONNECTED);

    /* 2. Arraste horizontal no centro NAO fecha o app e envia dx != 0 */
    s_mt_override_active = true;
    memset(&s_mt_override, 0, sizeof(s_mt_override));
    s_mt_override.count = 1;
    s_mt_override.x[0] = 80;
    s_mt_override.y[0] = 86;
    run_frames(2);
    s_mt_override.x[0] = 160;
    s_mt_override.y[0] = 86;
    run_frames(2);
    s_mt_override.count = 0;
    run_frames(2);
    if (!app_trackpad_is_running() || shell_ui_get_current_col() != 1 ||
        s_trk_send_cnt == 0 || s_trk_last_dx <= 0) {
        fprintf(stderr, "FAIL: trackpad drag failed (run=%d col=%d cnt=%d dx=%d)\n",
                (int)app_trackpad_is_running(), shell_ui_get_current_col(),
                s_trk_send_cnt, (int)s_trk_last_dx);
        s_mt_override_active = false;
        return 1;
    }

    /* Tambem garante que o pointer indev do LVGL nao dispara swipe horizontal */
    s_mt_override_active = false;
    lv_indev_t *touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, sim_ptr_read_cb);
    sim_ptr_drag(touch, 280, 86, 60, 86, 6);
    lv_indev_delete(touch);
    if (shell_ui_get_current_col() != 1 || !app_trackpad_is_running()) {
        fprintf(stderr, "FAIL: shell swipe must stay suspended on trackpad pad (col=%d)\n",
                shell_ui_get_current_col());
        return 1;
    }

    /* 3. Orientacao vertical via botao 'Orientacao' em Config. Trackpad mantendo sub-tela aberta em 172x320 */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    /* Foco: item 0 = 'Orientacao' (sem botao voltar) */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER); /* Horizontal -> Vertical 0 */
    run_frames(3);
    int lw = 0, lh = 0;
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320 || shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_APP_SETTINGS) {
        fprintf(stderr, "FAIL: portrait via UI expected 172x320 with settings open got %dx%d sub=%d\n",
                lw, lh, (int)shell_ui_get_top_subscreen());
        return 1;
    }
    int32_t sl_w = 0, sl_h = 0;
    if (!app_trackpad_get_settings_list_size(&sl_w, &sl_h) || sl_w > 172 || sl_h < 240) {
        fprintf(stderr, "FAIL: portrait settings list size invalid (%ldx%ld, expected w<=172 h>=240)\n",
                (long)sl_w, (long)sl_h);
        return 1;
    }
    /* Cicla para Vertical 180 e verifica novamente 172x320 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    trackpad_config_t cfg;
    (void)trackpad_storage_load_config(&cfg);
    if (cfg.orientation != APP_ORIENTATION_PORTRAIT_180) {
        fprintf(stderr, "FAIL: expected APP_ORIENTATION_PORTRAIT_180 got %d\n", (int)cfg.orientation);
        return 1;
    }
    /* Liga switch 'Fixar barras' via UI */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    shell_ui_pop_subscreen();
    run_frames(2);

    /* 4. Sair via HOME/BOOT restaura 320x172, encerra HID mouse e restaura phone_sync */
    shell_ui_handle_home_button();
    run_frames(4);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (app_trackpad_is_running() || ble_service_hid_mouse_is_active()) {
        fprintf(stderr, "FAIL: app_trackpad did not stop cleanly\n");
        return 1;
    }
    if (lw != 320 || lh != 172) {
        fprintf(stderr, "FAIL: exiting app_trackpad must restore 320x172 (got %dx%d)\n", lw, lh);
        return 1;
    }
    if (!ble_service_is_phone_server_enabled() || !ble_service_is_active()) {
        fprintf(stderr, "FAIL: exiting app_trackpad must restore phone_sync BLE server\n");
        return 1;
    }

    /* Libera phone_sync de volta ao estado zero-custo */
    phone_sync_release();
    ble_service_set_hid_mouse_send_hook(NULL);
    trackpad_storage_reset_for_test();
    run_frames(2);
    return 0;
}

static int run_hid_e2e_test(void)
{
    shell_ui_handle_home_button();
    run_frames(3);

    /* 1. Foco adaptativo: visivel com teclado, oculto no touch */
    send_hid_key(HID_ACTION_DOWN);
    run_frames(2);
    if (!shell_ui_is_focus_visible()) {
        fprintf(stderr, "FAIL: keyboard DOWN should show focus outline\n");
        return 1;
    }

    lv_indev_t *touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, sim_ptr_read_cb);
    s_sim_ptr.pressed = false;
    run_frames(2);
    sim_ptr_step(touch, true, 10, 10, 2);
    sim_ptr_step(touch, false, 10, 10, 2);
    if (shell_ui_is_focus_visible()) {
        fprintf(stderr, "FAIL: touch press must hide keyboard focus outline\n");
        lv_indev_delete(touch);
        return 1;
    }
    lv_indev_delete(touch);
    run_frames(1);

    /* 2. Card Configuracoes na 1a pagina (indice 2, mais a direita); Exemplo na pag 2 (col 1) */
    send_hid_key(HID_ACTION_DOWN);  /* index 0 = OBD2 Civic */
    send_hid_key(HID_ACTION_RIGHT); /* index 1 = Trackpad */
    send_hid_key(HID_ACTION_RIGHT); /* index 2 = Configuracoes */
    run_frames(1);
    if (shell_ui_get_focus_index() != 2) {
        fprintf(stderr, "FAIL: Launcher Settings card expected index 2 got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SETTINGS) {
        fprintf(stderr, "FAIL: ENTER on Launcher Settings card did not open Settings (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);

    /* Pag 2 (col 1) -> primeiro card = Relogio -> ENTER */
    send_hid_key(HID_ACTION_PAGE_NEXT);
    run_frames(2);
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    if (!app_clock_is_running() || shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: ENTER on focused Launcher card did not open app (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        return 1;
    }

    /* 3. Hierarquia BACK: pag 3 -> pag 2 -> pag 1 -> Sair? -> BACK volta ao app -> Sair? -> ENTER sai */
    send_hid_key(HID_ACTION_PAGE_NEXT);
    run_frames(2);
    if (shell_ui_get_current_col() != 2) {
        fprintf(stderr, "FAIL: PAGE_NEXT did not advance to col 2 (got %d)\n", shell_ui_get_current_col());
        return 1;
    }
    send_hid_key(HID_ACTION_PAGE_NEXT);
    run_frames(2);
    if (shell_ui_get_current_col() != 3) {
        fprintf(stderr, "FAIL: PAGE_NEXT did not advance to col 3 (got %d)\n", shell_ui_get_current_col());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_current_col() != 2) {
        fprintf(stderr, "FAIL: BACK on col 3 should go to col 2 (got %d)\n", shell_ui_get_current_col());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: BACK on col 2 should go to col 1 (got %d)\n", shell_ui_get_current_col());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_current_col() != 0 || !app_clock_is_running()) {
        fprintf(stderr, "FAIL: BACK on col 1 must open Exit Confirm keeping app running (col=%d running=%d)\n",
                shell_ui_get_current_col(), (int)app_clock_is_running());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_current_col() != 1 || !app_clock_is_running()) {
        fprintf(stderr, "FAIL: BACK on Exit Confirm must return to app without stopping (col=%d running=%d)\n",
                shell_ui_get_current_col(), (int)app_clock_is_running());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(3);
    if (app_clock_is_running() || shell_ui_get_current_col() != 0) {
        fprintf(stderr, "FAIL: ENTER on Exit Confirm must exit app to Launcher (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        return 1;
    }

    /* 4. System Info: Configuracoes + 11 itens somente-leitura (inclui Ultimo Reset) + Brilho slider = 13 */
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(3);
    bool orig_autorec = ble_service_get_auto_reconnect();
    (void)ble_service_set_auto_reconnect(false);

    if (shell_ui_get_focus_count() != 13) {
        fprintf(stderr, "FAIL: System Info expected 13 focus items got %d\n",
                shell_ui_get_focus_count());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* DOWN sem foco seleciona item 0 (Configuracoes - clicavel) */
    send_hid_key(HID_ACTION_DOWN);
    run_frames(1);
    if (!shell_ui_is_focus_visible() || shell_ui_get_focus_index() != 0 ||
        !shell_ui_is_focused_clickable()) {
        fprintf(stderr, "FAIL: DOWN on System Info expected clickable Configuracoes at 0 (vis=%d idx=%d clk=%d)\n",
                (int)shell_ui_is_focus_visible(), shell_ui_get_focus_index(),
                (int)shell_ui_is_focused_clickable());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* UP no topo para no item 0 (sem wraparound) */
    send_hid_key(HID_ACTION_UP);
    run_frames(1);
    if (shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: UP at top should stay at index 0 (got %d)\n",
                shell_ui_get_focus_index());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* DOWN vai para item 1 (Hora - nao clicavel); ENTER e no-op silencioso */
    send_hid_key(HID_ACTION_DOWN);
    run_frames(1);
    if (shell_ui_get_focus_index() != 1 || shell_ui_is_focused_clickable()) {
        fprintf(stderr, "FAIL: 2nd DOWN on System Info expected readonly Hora at 1 (idx=%d clk=%d)\n",
                shell_ui_get_focus_index(), (int)shell_ui_is_focused_clickable());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_NONE ||
        shell_ui_is_slider_editing() ||
        shell_ui_get_focus_index() != 1) {
        fprintf(stderr, "FAIL: ENTER on readonly item must be no-op (top=%d edit=%d idx=%d)\n",
                (int)shell_ui_get_top_subscreen(), (int)shell_ui_is_slider_editing(),
                shell_ui_get_focus_index());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* 9x DOWN percorre telemetria ate Bateria (index 10, nao clicavel) */
    for (int i = 0; i < 9; i++) {
        send_hid_key(HID_ACTION_DOWN);
    }
    run_frames(2);
    if (shell_ui_get_focus_index() != 10 || shell_ui_is_focused_clickable()) {
        fprintf(stderr, "FAIL: 9x DOWN on System Info expected readonly Bateria at 10 (idx=%d clk=%d)\n",
                shell_ui_get_focus_index(), (int)shell_ui_is_focused_clickable());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* 10x UP retorna a Configuracoes (index 0, clicavel) e ENTER abre Settings */
    for (int i = 0; i < 10; i++) {
        send_hid_key(HID_ACTION_UP);
    }
    run_frames(2);
    if (shell_ui_get_focus_index() != 0 || !shell_ui_is_focused_clickable()) {
        fprintf(stderr, "FAIL: 10x UP on System Info expected clickable Configuracoes at 0 (idx=%d clk=%d)\n",
                shell_ui_get_focus_index(), (int)shell_ui_is_focused_clickable());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SETTINGS) {
        fprintf(stderr, "FAIL: ENTER on Configuracoes did not open Settings subscreen (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* Settings focus order: 0=Config. Wi-Fi, 1=Config. Bluetooth, 2=Tela e Rotacao, 3=Config. Avancadas */
    send_hid_key(HID_ACTION_DOWN);
    run_frames(1);
    if (shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: Settings Configurar Wi-Fi expected index 0 got %d\n",
                shell_ui_get_focus_index());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN);
    run_frames(1);
    if (shell_ui_get_focus_index() != 1) {
        fprintf(stderr, "FAIL: Settings Config. Bluetooth expected index 1 got %d\n",
                shell_ui_get_focus_index());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_BT_CONFIG) {
        fprintf(stderr, "FAIL: ENTER on Config. Bluetooth did not open BT subscreen (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }

    /* Config. Bluetooth: 0=Buscar Bluetooth, 1=Sincr. Android, 2=Auto-recon. HID */
    bool orig_ps = phone_sync_get_boot_enabled();
    (void)phone_sync_set_boot_enabled(false);
    send_hid_key(HID_ACTION_DOWN); /* 0 = Buscar Bluetooth */
    send_hid_key(HID_ACTION_DOWN); /* 1 = Sincr. Android */
    run_frames(1);
    if (shell_ui_get_focus_index() != 1) {
        fprintf(stderr, "FAIL: BT config Sincr. Android expected index 1 got %d\n",
                shell_ui_get_focus_index());
        (void)phone_sync_set_boot_enabled(orig_ps);
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (!phone_sync_get_boot_enabled() || !phone_sync_is_active()) {
        fprintf(stderr, "FAIL: ENTER on Sincr. Android switch did not enable phone_sync\n");
        (void)phone_sync_set_boot_enabled(orig_ps);
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (phone_sync_get_boot_enabled() || phone_sync_is_active()) {
        fprintf(stderr, "FAIL: second ENTER on Sincr. Android switch did not disable phone_sync\n");
        (void)phone_sync_set_boot_enabled(orig_ps);
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    /* Valida toque no lado esquerdo (texto) da linha de switch alternando o switch */
    {
        lv_indev_t *sw_ptr = lv_indev_create();
        lv_indev_set_type(sw_ptr, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(sw_ptr, sim_ptr_read_cb);
        sim_ptr_step(sw_ptr, true, 60, 92, 2);
        sim_ptr_step(sw_ptr, false, 60, 92, 2);
        lv_indev_delete(sw_ptr);
        if (!phone_sync_get_boot_enabled()) {
            fprintf(stderr, "FAIL: clicking left side of Sincronizar Android row did not toggle switch\n");
            (void)phone_sync_set_boot_enabled(orig_ps);
            (void)ble_service_set_auto_reconnect(orig_autorec);
            return 1;
        }
        (void)phone_sync_set_boot_enabled(false);
    }
    (void)phone_sync_set_boot_enabled(orig_ps);

    send_hid_key(HID_ACTION_DOWN); /* 0 = Buscar Bluetooth (apos toque ocultar foco) */
    send_hid_key(HID_ACTION_DOWN); /* 1 = Sincr. Android */
    send_hid_key(HID_ACTION_DOWN); /* 2 = Auto-recon. HID */
    run_frames(1);
    if (shell_ui_get_focus_index() != 2) {
        fprintf(stderr, "FAIL: BT config Auto-recon. HID expected index 2 got %d\n",
                shell_ui_get_focus_index());
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (!ble_service_get_auto_reconnect()) {
        fprintf(stderr, "FAIL: ENTER on Auto-recon. HID switch did not enable auto-reconnect\n");
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (ble_service_get_auto_reconnect()) {
        fprintf(stderr, "FAIL: second ENTER on Auto-recon. HID switch did not disable auto-reconnect\n");
        (void)ble_service_set_auto_reconnect(orig_autorec);
        return 1;
    }
    (void)ble_service_set_auto_reconnect(orig_autorec);

    /* BACK para Configuracoes -> index 3 (Config. Avancadas) */
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SETTINGS) {
        fprintf(stderr, "FAIL: BACK from BT config did not return to Settings (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        return 1;
    }
    for (int i = 0; i < 4; i++) {
        send_hid_key(HID_ACTION_DOWN);
    }
    run_frames(1);
    if (shell_ui_get_focus_index() != 3) {
        fprintf(stderr, "FAIL: Settings Config. Avancadas expected index 3 got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ADVANCED) {
        fprintf(stderr, "FAIL: ENTER on Config. Avancadas did not open Advanced subscreen (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        return 1;
    }

    /* Config. Avancadas: 0=OTA, 1=Atualizar via GitHub, 2=Logs Wi-Fi, 3=Logs no SD, 4=Formatar SD */
    for (int i = 0; i < 5; i++) {
        send_hid_key(HID_ACTION_DOWN);
    }
    run_frames(1);
    if (shell_ui_get_focus_index() != 4) {
        fprintf(stderr, "FAIL: Advanced Formatar SD expected index 4 got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_focus_count() != 2 || shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: Formatar SD modal expected focus 0/2 (Cancelar), got %d/%d\n",
                shell_ui_get_focus_index(), shell_ui_get_focus_count());
        return 1;
    }
    send_hid_key(HID_ACTION_RIGHT);
    run_frames(1);
    if (shell_ui_get_focus_index() != 1) {
        fprintf(stderr, "FAIL: Formatar SD modal RIGHT expected focus 1 (Formatar), got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_LEFT);
    run_frames(1);
    if (shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: Formatar SD modal LEFT expected focus 0 (Cancelar), got %d\n",
                shell_ui_get_focus_index());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ADVANCED ||
        shell_ui_get_focus_count() <= 2) {
        fprintf(stderr, "FAIL: BACK did not close Formatar SD modal cleanly (top=%d cnt=%d)\n",
                (int)shell_ui_get_top_subscreen(), shell_ui_get_focus_count());
        return 1;
    }
    /* Reabre para garantir que s_confirm_box foi limpo no BACK e confirma formatacao mock */
    send_hid_key(HID_ACTION_UP);
    run_frames(1);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_focus_count() != 2 || shell_ui_get_focus_index() != 0) {
        fprintf(stderr, "FAIL: Formatar SD modal did not reopen cleanly (idx=%d cnt=%d)\n",
                shell_ui_get_focus_index(), shell_ui_get_focus_count());
        return 1;
    }
    send_hid_key(HID_ACTION_RIGHT);
    run_frames(1);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_ADVANCED ||
        shell_ui_get_focus_count() <= 2) {
        fprintf(stderr, "FAIL: Confirming Formatar SD modal failed to close cleanly (top=%d cnt=%d)\n",
                (int)shell_ui_get_top_subscreen(), shell_ui_get_focus_count());
        return 1;
    }

    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_NONE) {
        fprintf(stderr, "FAIL: BACK from Settings did not return to System Info (top=%d)\n",
                (int)shell_ui_get_top_subscreen());
        return 1;
    }

    /* 5. UP sem foco vai direto ao ultimo item (Brilho slider = index 11), sem wrap em DOWN */
    uint8_t orig_b = pc_mocks_get_brightness();
    pc_mocks_set_brightness(50, true);
    shell_ui_refresh_launcher();
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(3);
    send_hid_key(HID_ACTION_UP);
    run_frames(1);
    if (shell_ui_get_focus_index() != 12) {
        fprintf(stderr, "FAIL: UP from no-focus on System Info expected slider index 12 got %d\n",
                shell_ui_get_focus_index());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN);
    run_frames(1);
    if (shell_ui_get_focus_index() != 12) {
        fprintf(stderr, "FAIL: DOWN at bottom should stay at index 12 (got %d)\n",
                shell_ui_get_focus_index());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    send_hid_key(HID_ACTION_ENTER);
    run_frames(1);
    if (!shell_ui_is_slider_editing()) {
        fprintf(stderr, "FAIL: ENTER on Brilho slider did not enter edit mode\n");
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    send_hid_key(HID_ACTION_RIGHT);
    run_frames(1);
    if (pc_mocks_get_brightness() != 55) {
        fprintf(stderr, "FAIL: slider edit RIGHT expected 55 got %u\n",
                (unsigned)pc_mocks_get_brightness());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    send_hid_key(HID_ACTION_LEFT);
    run_frames(1);
    if (pc_mocks_get_brightness() != 50) {
        fprintf(stderr, "FAIL: slider edit LEFT expected 50 got %u\n",
                (unsigned)pc_mocks_get_brightness());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(1);
    if (shell_ui_is_slider_editing()) {
        fprintf(stderr, "FAIL: BACK did not exit slider edit mode\n");
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    /* UP sobe do slider (12) para Ultimo Reset (11) */
    send_hid_key(HID_ACTION_UP);
    run_frames(1);
    if (shell_ui_get_focus_index() != 11) {
        fprintf(stderr, "FAIL: UP from slider expected Ultimo Reset index 11 got %d\n",
                shell_ui_get_focus_index());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    /* LEFT fora de edicao move 1 pagina para a esquerda no Launcher sem alterar brilho */
    int expected_left_col = shell_ui_get_total_cols() - 2;
    send_hid_key(HID_ACTION_LEFT);
    run_frames(2);
    if (shell_ui_get_current_col() != expected_left_col || pc_mocks_get_brightness() != 50) {
        fprintf(stderr, "FAIL: LEFT outside slider edit expected col=%d bright=50 got col=%d bright=%u\n",
                expected_left_col, shell_ui_get_current_col(), (unsigned)pc_mocks_get_brightness());
        pc_mocks_set_brightness(orig_b, true);
        return 1;
    }
    pc_mocks_set_brightness(orig_b, true);

    /* 6. Passkey popup & BACK */
    uint8_t dummy_mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    shell_ui_show_passkey_popup(123456, dummy_mac);
    run_frames(2);
    if (!shell_ui_is_passkey_popup_visible()) {
        fprintf(stderr, "FAIL: passkey popup did not appear\n");
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_is_passkey_popup_visible()) {
        fprintf(stderr, "FAIL: BACK did not close passkey popup\n");
        return 1;
    }

    /* 7. BLE Mouse cursor on demand + clamp + hide */
    shell_ui_set_mouse_visible(true);
    shell_ui_handle_mouse_report(500, -500, 0, 0);
    run_frames(2);
    int32_t mx = -1, my = -1;
    shell_ui_get_mouse_pos(&mx, &my);
    if (!shell_ui_is_mouse_visible() || mx != 319 || my != 0) {
        fprintf(stderr, "FAIL: BLE mouse cursor clamp failed (vis=%d x=%d y=%d)\n",
                (int)shell_ui_is_mouse_visible(), (int)mx, (int)my);
        shell_ui_set_mouse_visible(false);
        return 1;
    }
    shell_ui_set_mouse_visible(false);
    run_frames(2);
    if (shell_ui_is_mouse_visible()) {
        fprintf(stderr, "FAIL: BLE mouse cursor did not hide\n");
        return 1;
    }

    shell_ui_handle_home_button();
    run_frames(3);
    return 0;
}

static int run_pointer_swipe_over_buttons_test(void)
{
    uint8_t orig_brightness = pc_mocks_get_brightness();
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, sim_ptr_read_cb);
    s_sim_ptr.pressed = false;
    s_sim_ptr.x = 0;
    s_sim_ptr.y = 0;
    run_frames(2);

    /* Ensure Launcher col 0 */
    shell_ui_handle_home_button();
    run_frames(3);

    /* 1. Swipe left starting ON TOP of Launcher Settings card (card 2 @ X=262) */
    sim_ptr_drag(indev, 262, 90, 120, 90, 6);
    if (app_clock_is_running() || shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: swipe over Launcher card failed (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        lv_indev_delete(indev);
        return 1;
    }

    /* 2. Horizontal drag on brightness slider in System Info must NOT swipe away */
    int sys_col = shell_ui_get_total_cols() - 1;
    shell_ui_goto_col(sys_col);
    run_frames(2);
    uint8_t b_before = pc_mocks_get_brightness();
    sim_ptr_drag(indev, 120, 159, 230, 159, 5);
    if (shell_ui_get_current_col() != sys_col) {
        fprintf(stderr, "FAIL: dragging brightness slider triggered swipe (col=%d expected=%d)\n",
                shell_ui_get_current_col(), sys_col);
        lv_indev_delete(indev);
        return 1;
    }
    if (pc_mocks_get_brightness() == b_before) {
        fprintf(stderr, "FAIL: dragging brightness slider did not update brightness\n");
        lv_indev_delete(indev);
        return 1;
    }
    pc_mocks_set_brightness(orig_brightness, true);

    /* 3. Swipe right returns 1 col, then go to col 0 and tap card "Relógio" */
    sim_ptr_drag(indev, 80, 89, 200, 89, 5);
    if (shell_ui_get_current_col() != sys_col - 1) {
        fprintf(stderr, "FAIL: swipe right from System Info failed (col=%d expected=%d)\n",
                shell_ui_get_current_col(), sys_col - 1);
        lv_indev_delete(indev);
        return 1;
    }
    shell_ui_goto_col(1); /* Pagina 2: Relogio @ X=58, Twitch @ X=160, YouTube @ X=262 */
    run_frames(2);
    sim_ptr_step(indev, true, 58, 90, 2);
    sim_ptr_step(indev, true, 61, 91, 1); /* 3 px jitter: still a click */
    sim_ptr_step(indev, false, 61, 91, 3);
    if (!app_clock_is_running() || shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: normal tap on Launcher card did not open app (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        lv_indev_delete(indev);
        return 1;
    }

    /* 4. Exact video bug: swipe left ON TOP of "Sair de Relógio?" card must return to app col 1 */
    shell_ui_goto_col(0);
    run_frames(3);
    sim_ptr_drag(indev, 220, 86, 100, 86, 6);
    if (!app_clock_is_running() || shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: swipe left over Exit card broke (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        lv_indev_delete(indev);
        return 1;
    }

    /* 5. Single-frame fast flick over "Sair de Relógio?" card */
    shell_ui_goto_col(0);
    run_frames(3);
    sim_ptr_step(indev, true, 220, 86, 1);
    sim_ptr_step(indev, false, 100, 86, 2);
    if (!app_clock_is_running() || shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: fast flick over Exit card broke (running=%d col=%d)\n",
                (int)app_clock_is_running(), shell_ui_get_current_col());
        lv_indev_delete(indev);
        return 1;
    }

    /* 6. Swipe left starting ON TOP of clickable Clock face must NOT toggle Digital<->Analog */
    clock_face_style_t face_before = app_clock_get_face_style();
    sim_ptr_drag(indev, 160, 90, 40, 90, 6);
    if (app_clock_get_face_style() != face_before || shell_ui_get_current_col() != 2) {
        fprintf(stderr, "FAIL: swipe over Clock face failed (face=%d->%d col=%d)\n",
                (int)face_before, (int)app_clock_get_face_style(),
                shell_ui_get_current_col());
        lv_indev_delete(indev);
        return 1;
    }

    /* Cleanup */
    shell_ui_handle_home_button();
    run_frames(3);
    lv_indev_delete(indev);
    run_frames(2);
    return 0;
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

static int save_shot(const char *dir, const char *name)
{
    run_frames(4);
    lv_refr_now(NULL);
    run_frames(2);
    char path[512];
    snprintf(path, sizeof(path), "%s\\%s", dir, name);
    if (!pc_display_save_bmp(path)) {
        fprintf(stderr, "FAIL: could not save screenshot '%s'\n", path);
        return 1;
    }
    printf("[SHOT] %s\n", path);
    fflush(stdout);
    return 0;
}

static int run_capture_portrait(const char *dir)
{
    CreateDirectoryA(dir, NULL);
    int rc = 0;

    /* 0. Horizontal Launcher (Grafite Fosco padrao + live GPS icon) */
    phone_sync_on_connection_changed(true);
    phone_sync_on_gps_payload("-23.5505,-46.6333,72.5,5.0", lv_tick_get());
    (void)ui_theme_set_active(UI_THEME_GRAPHITE, false);
    pc_mocks_set_rotation(90U);
    shell_ui_refresh_theme();
    shell_ui_handle_home_button();
    rc |= save_shot(dir, "00_launcher_landscape.bmp");

    /* 0b. Horizontal Launcher (Classic) */
    (void)ui_theme_set_active(UI_THEME_CLASSIC, false);
    shell_ui_refresh_theme();
    rc |= save_shot(dir, "00b_launcher_classic.bmp");
    /* 0c. Horizontal Launcher (Grafite Escuro) */
    (void)ui_theme_set_active(UI_THEME_GRAPHITE_DARK, false);
    shell_ui_refresh_theme();
    rc |= save_shot(dir, "00c_launcher_graphite_dark.bmp");
    (void)ui_theme_set_active(UI_THEME_GRAPHITE, false);
    shell_ui_refresh_theme();

    pc_mocks_set_rotation(0U);
    run_frames(4);
    int lw = 0, lh = 0;
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320) {
        fprintf(stderr, "FAIL: capture-portrait expected 172x320 got %dx%d\n", lw, lh);
        return 1;
    }

    /* 1. Launcher vertical */
    shell_ui_handle_home_button();
    rc |= save_shot(dir, "01_launcher.bmp");

    /* 2. System Info (with green GPS icon) */
    phone_sync_on_gps_payload("-23.5505,-46.6333,72.5,5.0", lv_tick_get());
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(2);
    system_info_screen_refresh_now();
    rc |= save_shot(dir, "02_system_info.bmp");

    /* 3. Settings + Tela e Rotacao + Temas */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    rc |= save_shot(dir, "03_settings.bmp");
    shell_ui_push_subscreen(SHELL_SUBSCREEN_ROTATION);
    rc |= save_shot(dir, "03a_rotation.bmp");
    shell_ui_push_subscreen(SHELL_SUBSCREEN_THEMES);
    rc |= save_shot(dir, "03b_themes.bmp");
    shell_ui_pop_subscreen();
    shell_ui_pop_subscreen();

    /* 4. BLE Scan */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    rc |= save_shot(dir, "04_ble_scan.bmp");
    shell_ui_pop_subscreen();

    /* 5. OTA */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_OTA);
    rc |= save_shot(dir, "05_ota.bmp");
    shell_ui_pop_subscreen();

    /* 6. Wi-Fi Logs */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_LOGS);
    rc |= save_shot(dir, "06_wifi_logs.bmp");
    shell_ui_pop_subscreen();
    ota_service_stop_log_session();

    /* 7. Passkey Popup */
    shell_ui_handle_home_button();
    uint8_t dummy_mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xE1, 0x41};
    shell_ui_show_passkey_popup(482910U, dummy_mac);
    rc |= save_shot(dir, "07_passkey.bmp");
    shell_ui_hide_passkey_popup();

    /* 8-11b. app_clock */
    if (!shell_ui_open_app("app_clock")) return 1;
    app_manager_tick(1000);
    app_manager_tick(1000);
    shell_ui_goto_col(0);
    rc |= save_shot(dir, "08_exit_app.bmp");
    shell_ui_goto_col(1);
    rc |= save_shot(dir, "09_clock_digital.bmp");
    app_clock_test_toggle_face();
    run_frames(2);
    rc |= save_shot(dir, "10_clock_analog.bmp");
    app_clock_test_toggle_face();
    shell_ui_goto_col(2);
    app_clock_test_toggle_stopwatch();
    app_manager_tick(12300);
    app_clock_test_lap_stopwatch();
    app_manager_tick(4500);
    rc |= save_shot(dir, "10b_clock_sw.bmp");
    shell_ui_goto_col(3);
    rc |= save_shot(dir, "11_clock_timer.bmp");
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    rc |= save_shot(dir, "11b_clock_cfg.bmp");
    shell_ui_handle_home_button();

    /* 12-15. app_obd2 (sim mode with live data, trail & trip markers) */
    if (!shell_ui_open_app("app_obd2")) return 1;
    app_obd2_set_sim_mode(true);
    phone_sync_on_connection_changed(true);
    phone_sync_on_gps_payload("-23.5505,-46.6333,72.5,5.0", lv_tick_get());
    for (int i = 0; i < 48; i++) {
        app_manager_tick(250);
    }
    shell_ui_goto_col(1);
    rc |= save_shot(dir, "12_obd_dash.bmp");
    phone_sync_on_gps_payload("-23.5505,-46.6333,78.0,4.0", lv_tick_get());
    shell_ui_goto_col(2);
    rc |= save_shot(dir, "13_obd_efficiency.bmp");
    phone_sync_on_gps_payload("-23.5505,-46.6333,104.0,4.0", lv_tick_get());
    shell_ui_goto_col(3);
    rc |= save_shot(dir, "14_obd_speed.bmp");
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    rc |= save_shot(dir, "15_obd_cfg.bmp");
    app_obd2_set_sim_mode(false);
    shell_ui_handle_home_button();
    phone_sync_on_connection_changed(false);

    /* 16-18. app_trackpad */
    trackpad_storage_reset_for_test();
    if (!shell_ui_open_app("app_trackpad")) return 1;
    rc |= save_shot(dir, "16_trackpad_pad.bmp");
    shell_ui_handle_home_button();

    trackpad_config_t tcfg;
    (void)trackpad_storage_load_config(&tcfg);
    tcfg.pin_bars = true;
    (void)trackpad_storage_save_config(&tcfg);
    if (!shell_ui_open_app("app_trackpad")) return 1;
    rc |= save_shot(dir, "17_trackpad_pinned.bmp");
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    rc |= save_shot(dir, "18_trackpad_cfg.bmp");
    shell_ui_handle_home_button();
    trackpad_storage_reset_for_test();

    pc_mocks_set_rotation(90U);
    run_frames(3);
    if (rc == 0) {
        printf("CAPTURE_PORTRAIT_OK\n");
        fflush(stdout);
    }
    return rc;
}

static int run_portrait_e2e_test(lv_display_t *disp)
{
    int lw = 0, lh = 0;
    pc_mocks_set_rotation(0U);
    run_frames(4);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320 || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_0) {
        fprintf(stderr, "FAIL: portrait 0 deg expected 172x320 rot0 got %dx%d rot=%d\n",
                lw, lh, (int)lv_display_get_rotation(disp));
        return 1;
    }
    if (launcher_screen_get_cards_per_page() != 4 || launcher_screen_get_page_count() != 2) {
        fprintf(stderr, "FAIL: portrait launcher expected 4 cards/page & 2 pages got %d / %d\n",
                launcher_screen_get_cards_per_page(), launcher_screen_get_page_count());
        return 1;
    }

    /* Swipe Launcher (p0 -> p1 -> System Info) -> Settings -> BLE Scan -> OTA -> Wi-Fi Logs */
    shell_ui_handle_home_button();
    run_frames(2);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(2);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    if (shell_ui_get_current_col() != shell_ui_get_total_cols() - 1) {
        fprintf(stderr, "FAIL: portrait swipe to System Info failed (col=%d)\n", shell_ui_get_current_col());
        return 1;
    }
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SETTINGS);
    run_frames(2);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_BLE_SCAN);
    run_frames(2);
    shell_ui_pop_subscreen();
    shell_ui_push_subscreen(SHELL_SUBSCREEN_OTA);
    run_frames(2);
    shell_ui_pop_subscreen();
    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_LOGS);
    run_frames(2);
    shell_ui_pop_subscreen();
    ota_service_stop_log_session();
    shell_ui_handle_home_button();
    run_frames(2);

    /* BLE mouse cursor clamp in portrait (171, 319) */
    shell_ui_set_mouse_visible(true);
    shell_ui_handle_mouse_report(500, 500, 0, 0);
    int32_t mx = -1, my = -1;
    shell_ui_get_mouse_pos(&mx, &my);
    if (mx != 171 || my != 319) {
        fprintf(stderr, "FAIL: portrait mouse clamp expected (171,319) got (%d,%d)\n", (int)mx, (int)my);
        shell_ui_set_mouse_visible(false);
        return 1;
    }
    shell_ui_set_mouse_visible(false);

    /* app_clock in portrait */
    if (!shell_ui_open_app("app_clock")) return 1;
    run_frames(2);
    shell_ui_goto_col(2);
    run_frames(2);
    shell_ui_goto_col(3);
    run_frames(2);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    shell_ui_handle_home_button();
    run_frames(2);

    /* app_obd2 in portrait */
    if (!shell_ui_open_app("app_obd2")) return 1;
    run_frames(2);
    app_obd2_set_sim_mode(true);
    shell_ui_goto_col(1); run_frames(2);
    shell_ui_goto_col(2); run_frames(2);
    shell_ui_goto_col(3); run_frames(2);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS); run_frames(2);
    app_obd2_set_sim_mode(false);
    shell_ui_handle_home_button();
    run_frames(3);

    /* app_trackpad with SYSTEM (stays 172x320) -> Edge Scroll portrait -> LANDSCAPE override -> exit */
    trackpad_storage_reset_for_test();
    if (!shell_ui_open_app("app_trackpad")) return 1;
    run_frames(3);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320) {
        fprintf(stderr, "FAIL: app_trackpad SYSTEM under portrait must stay 172x320 got %dx%d\n", lw, lh);
        return 1;
    }
    /* Edge scroll com 1 dedo na borda direita (x=160) em retrato 172x320 */
    ble_service_set_hid_mouse_send_hook(trk_send_hook);
    s_trk_send_cnt = 0;
    s_trk_last_dx = 0;
    s_trk_last_wh = 0;
    s_mt_override_active = true;
    memset(&s_mt_override, 0, sizeof(s_mt_override));
    s_mt_override.count = 1U;
    s_mt_override.x[0] = 160;
    s_mt_override.y[0] = 210;
    run_frames(2);
    s_mt_override.y[0] = 120;
    run_frames(3);
    s_mt_override.count = 0U;
    run_frames(2);
    s_mt_override_active = false;
    ble_service_set_hid_mouse_send_hook(NULL);
    if (s_trk_send_cnt == 0 || s_trk_last_wh == 0 || s_trk_last_dx != 0) {
        fprintf(stderr, "FAIL: portrait edge scroll failed (cnt=%d wh=%d dx=%d)\n",
                s_trk_send_cnt, (int)s_trk_last_wh, (int)s_trk_last_dx);
        return 1;
    }
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    /* Cycle: SYSTEM -> PORTRAIT_0 -> PORTRAIT_180 -> LANDSCAPE */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER); run_frames(3); /* PORTRAIT_0 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER); run_frames(3); /* PORTRAIT_180 */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER); run_frames(3); /* LANDSCAPE */
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 320 || lh != 172) {
        fprintf(stderr, "FAIL: app_trackpad LANDSCAPE override expected 320x172 got %dx%d\n", lw, lh);
        return 1;
    }
    shell_ui_handle_home_button();
    run_frames(4);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 172 || lh != 320) {
        fprintf(stderr, "FAIL: exiting app_trackpad must restore system portrait 172x320 got %dx%d\n", lw, lh);
        return 1;
    }
    trackpad_storage_reset_for_test();

    /* Restore landscape 90 deg */
    pc_mocks_set_rotation(90U);
    run_frames(4);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (lw != 320 || lh != 172) {
        fprintf(stderr, "FAIL: restoring 90 deg expected 320x172 got %dx%d\n", lw, lh);
        return 1;
    }
    return 0;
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

    /* 4-way rotation toggle cycle: 90 -> 180 -> 270 -> 0 -> 90 */
    int lw = 0, lh = 0;
    uint16_t r = pc_mocks_toggle_rotation();
    run_frames(3);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (r != 180U || lw != 172 || lh != 320 || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_180) {
        fprintf(stderr, "FAIL: rot 180 expected 172x320 rot180 got %u %dx%d rot=%d\n",
                (unsigned)r, lw, lh, (int)lv_display_get_rotation(disp));
        return 1;
    }
    r = pc_mocks_toggle_rotation();
    run_frames(3);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (r != 270U || lw != 320 || lh != 172 || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_180) {
        fprintf(stderr, "FAIL: rot 270 expected 320x172 rot180 got %u %dx%d rot=%d\n",
                (unsigned)r, lw, lh, (int)lv_display_get_rotation(disp));
        return 1;
    }
    r = pc_mocks_toggle_rotation();
    run_frames(3);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (r != 0U || lw != 172 || lh != 320 || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_0) {
        fprintf(stderr, "FAIL: rot 0 expected 172x320 rot0 got %u %dx%d rot=%d\n",
                (unsigned)r, lw, lh, (int)lv_display_get_rotation(disp));
        return 1;
    }
    r = pc_mocks_toggle_rotation();
    run_frames(3);
    (void)pc_display_get_logical_size(&lw, &lh);
    if (r != 90U || lw != 320 || lh != 172 || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_0) {
        fprintf(stderr, "FAIL: rot 90 expected 320x172 rot0 got %u %dx%d rot=%d\n",
                (unsigned)r, lw, lh, (int)lv_display_get_rotation(disp));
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

    /* 2. Launch app_clock (opens at Col 1) */
    if (!shell_ui_open_app("app_clock")) {
        fprintf(stderr, "FAIL: failed opening app_clock\n");
        return 1;
    }
    run_frames(4);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: app should open on col 1\n");
        return 1;
    }

    /* Tick clock before entering Exit warning */
    app_manager_tick(1000);
    app_manager_tick(1000);
    uint32_t before_exit_warn = app_clock_get_tick_count();
    if (before_exit_warn < 2) {
        fprintf(stderr, "FAIL: clock tick count did not advance\n");
        return 1;
    }

    /* 3. Swipe right from Page 1 -> Exit App warning (Col 0) without stopping app */
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    run_frames(4);
    if (shell_ui_get_current_col() != 0 || !app_clock_is_running()) {
        fprintf(stderr, "FAIL: Exit warning must keep app running on col 0\n");
        return 1;
    }

    /* Clock keeps ticking on Exit screen */
    app_manager_tick(1000);

    /* 4. Swipe left returns to app seamlessly with preserved tick count */
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(4);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: swipe left from exit should return to col 1\n");
        return 1;
    }
    if (app_clock_get_tick_count() <= before_exit_warn) {
        fprintf(stderr, "FAIL: clock tick count did not stay alive across exit warning\n");
        return 1;
    }

    /* 5. Page 2 -> Page 3 -> System Info -> App Settings */
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(3);

    /* 6. Home exits cleanly to Launcher and frees app */
    shell_ui_handle_home_button();
    run_frames(4);
    if (app_clock_is_running() || shell_ui_get_current_col() != 0) {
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

    if (!shell_ui_open_app("app_clock")) {
        fprintf(stderr, "FAIL: cycle 2 failed opening app_clock\n");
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
    shell_ui_navigate_swipe(SHELL_SWIPE_LEFT);
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(3);
    shell_ui_handle_home_button();
    run_frames(4);

    /* Open app_clock -> OTA stops app, starts SoftAP and keeps screen on */
    if (!shell_ui_open_app("app_clock")) {
        fprintf(stderr, "FAIL: failed reopening app_clock for OTA test\n");
        return 1;
    }
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_OTA);
    run_frames(4);
    if (app_clock_is_running()) {
        fprintf(stderr, "FAIL: opening OTA must stop active app\n");
        return 1;
    }
    if (!wifi_service_is_active() || !wifi_service_is_softap_active()) {
        fprintf(stderr, "FAIL: OTA screen must acquire Wi-Fi and start SoftAP\n");
        return 1;
    }
    if (!shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: OTA screen must keep screen on\n");
        return 1;
    }

    /* Active OTA upload blocks swipe right, pop and Home button */
    ota_status_t ost;
    ota_service_get_status(&ost);
    if (ota_service_handle_upload_begin(ost.creds.pin, 1024, 4U * 1024U * 1024U, false) != 200) {
        fprintf(stderr, "FAIL: simulated OTA upload begin rejected\n");
        return 1;
    }
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    shell_ui_handle_home_button();
    run_frames(3);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_OTA) {
        fprintf(stderr, "FAIL: OTA upload must block back/swipe/Home\n");
        return 1;
    }

    ota_service_handle_upload_abort("Smoke test abort");
    run_frames(2);
    shell_ui_pop_subscreen();
    run_frames(3);
    if (wifi_service_is_active() || shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: leaving OTA must release Wi-Fi and allow screen sleep\n");
        return 1;
    }

    /* GitHub OTA: stops active app, checks stable/prerelease, handles no-wifi, blocks exit while downloading */
    ota_github_sim_set_no_wifi(false);
    ota_github_sim_set_current_version("v1.0.0");
    if (!shell_ui_open_app("app_clock")) {
        fprintf(stderr, "FAIL: failed reopening app_clock for GitHub OTA test\n");
        return 1;
    }
    run_frames(3);
    shell_ui_push_subscreen(SHELL_SUBSCREEN_GITHUB_OTA);
    run_frames(4);
    if (app_clock_is_running()) {
        fprintf(stderr, "FAIL: opening GitHub OTA must stop active app\n");
        return 1;
    }
    if (!wifi_service_is_active()) {
        fprintf(stderr, "FAIL: GitHub OTA must acquire Wi-Fi\n");
        return 1;
    }
    if (shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: idle GitHub OTA READY screen must allow screen sleep\n");
        return 1;
    }
    ota_gh_status_t ghst;
    ota_github_get_status(&ghst);
    if (ghst.state != OTA_GH_STATE_READY || strcmp(ghst.release.tag_name, "v1.1.0") != 0 || ghst.version_cmp <= 0) {
        fprintf(stderr, "FAIL: GitHub OTA expected READY v1.1.0 cmp>0 got state=%d tag=%s cmp=%d\n",
                (int)ghst.state, ghst.release.tag_name, ghst.version_cmp);
        return 1;
    }
    if (!ota_github_start_check(true)) {
        fprintf(stderr, "FAIL: GitHub OTA prerelease check failed\n");
        return 1;
    }
    run_frames(2);
    ota_github_get_status(&ghst);
    if (ghst.state != OTA_GH_STATE_READY || strcmp(ghst.release.tag_name, "v1.2.0-rc.1") != 0 || !ghst.release.is_prerelease) {
        fprintf(stderr, "FAIL: GitHub OTA expected prerelease v1.2.0-rc.1 got state=%d tag=%s pre=%d\n",
                (int)ghst.state, ghst.release.tag_name, (int)ghst.release.is_prerelease);
        return 1;
    }
    ota_github_sim_set_no_wifi(true);
    if (!ota_github_start_check(false)) {
        fprintf(stderr, "FAIL: GitHub OTA no-wifi check call failed\n");
        return 1;
    }
    run_frames(2);
    ota_github_get_status(&ghst);
    if (ghst.state != OTA_GH_STATE_NO_WIFI || wifi_service_is_active()) {
        fprintf(stderr, "FAIL: GitHub OTA NO_WIFI must release Wi-Fi (state=%d wifi=%d)\n",
                (int)ghst.state, wifi_service_is_active() ? 1 : 0);
        return 1;
    }
    ota_github_sim_set_no_wifi(false);
    if (!ota_github_start_check(false)) {
        fprintf(stderr, "FAIL: GitHub OTA re-check after wifi restore failed\n");
        return 1;
    }
    run_frames(2);
    if (!ota_github_start_install() || !ota_service_is_busy()) {
        fprintf(stderr, "FAIL: GitHub OTA start_install must mark ota_service busy\n");
        return 1;
    }
    if (!shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: GitHub OTA download must keep screen on\n");
        return 1;
    }
    run_frames(3);
    shell_ui_navigate_swipe(SHELL_SWIPE_RIGHT);
    shell_ui_handle_home_button();
    run_frames(3);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_GITHUB_OTA) {
        fprintf(stderr, "FAIL: GitHub OTA download must block back/swipe/Home\n");
        return 1;
    }
    ota_github_sim_abort_download("Smoke test abort");
    run_frames(2);
    shell_ui_pop_subscreen();
    run_frames(3);
    if (wifi_service_is_active() || shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: leaving GitHub OTA must release Wi-Fi and allow screen sleep\n");
        return 1;
    }

    /* Wi-Fi Logs screen starts session, stays alive in background, stops explicitly */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_WIFI_LOGS);
    run_frames(3);
    if (!ota_service_is_log_active() || !wifi_service_is_active()) {
        fprintf(stderr, "FAIL: Wi-Fi Logs screen must activate log session and Wi-Fi\n");
        return 1;
    }
    shell_ui_pop_subscreen();
    run_frames(2);
    if (!ota_service_is_log_active() || !wifi_service_is_active()) {
        fprintf(stderr, "FAIL: Wi-Fi Logs must stay active in background after leaving screen\n");
        return 1;
    }
    ota_service_stop_log_session();
    if (wifi_service_is_active() || ota_service_is_log_active()) {
        fprintf(stderr, "FAIL: stopping Wi-Fi Logs must release Wi-Fi\n");
        return 1;
    }

    /* SD Logs screen (landscape + portrait) */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_SD_LOGS);
    run_frames(3);
    if (shell_ui_get_top_subscreen() != SHELL_SUBSCREEN_SD_LOGS) {
        fprintf(stderr, "FAIL: SD Logs screen did not open\n");
        return 1;
    }
    if (shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: idle SD Logs screen must allow screen sleep\n");
        return 1;
    }
    if (!ota_service_start_sd_log_session() || !ota_service_is_sd_log_session_active()) {
        fprintf(stderr, "FAIL: SD Logs Wi-Fi session did not start\n");
        return 1;
    }
    run_frames(3);
    if (!shell_ui_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: SD Logs Wi-Fi session must keep screen on\n");
        return 1;
    }
    /* Rotate to portrait and back while on SD Logs screen */
    (void)pc_display_set_rotation_deg(0U);
    shell_ui_on_rotation_changed();
    run_frames(3);
    (void)pc_display_set_rotation_deg(90U);
    shell_ui_on_rotation_changed();
    run_frames(2);
    shell_ui_pop_subscreen();
    run_frames(2);
    if (!ota_service_is_sd_log_session_active()) {
        fprintf(stderr, "FAIL: SD Logs Wi-Fi session must stay active in background\n");
        return 1;
    }
    ota_service_stop_sd_log_session();
    if (ota_service_is_sd_log_session_active() || wifi_service_is_active()) {
        fprintf(stderr, "FAIL: stopping SD Logs Wi-Fi session must release Wi-Fi\n");
        return 1;
    }

    shell_ui_handle_home_button();
    run_frames(4);

    if (run_pointer_swipe_over_buttons_test() != 0) {
        return 1;
    }

    if (run_hid_e2e_test() != 0) {
        return 1;
    }

    /* 8. Phone Sync 3-state GPS icon in System Info + app_obd2 E2E */
    shell_ui_goto_col(shell_ui_get_total_cols() - 1);
    run_frames(2);
    phone_sync_on_connection_changed(false);
    system_info_screen_refresh_now();
    if (system_info_screen_get_rendered_gps_state() != PHONE_GPS_DISCONNECTED) {
        fprintf(stderr, "FAIL: System Info GPS icon expected DISCONNECTED\n");
        return 1;
    }
    phone_sync_on_connection_changed(true);
    system_info_screen_refresh_now();
    if (system_info_screen_get_rendered_gps_state() != PHONE_GPS_CONNECTED_NO_FIX) {
        fprintf(stderr, "FAIL: System Info GPS icon expected CONNECTED_NO_FIX\n");
        return 1;
    }
    uint32_t tnow = lv_tick_get();
    phone_sync_on_gps_payload("-23.5505,-46.6333,72.5,5.0", tnow);
    system_info_screen_refresh_now();
    float gps_spd = 0.0f;
    if (system_info_screen_get_rendered_gps_state() != PHONE_GPS_VALID ||
        !phone_sync_get_speed(tnow, &gps_spd) || gps_spd < 70.0f) {
        fprintf(stderr, "FAIL: System Info GPS icon expected VALID (spd=%.1f)\n", gps_spd);
        return 1;
    }
    phone_sync_on_connection_changed(false);
    system_info_screen_refresh_now();
    if (system_info_screen_get_rendered_gps_state() != PHONE_GPS_DISCONNECTED) {
        fprintf(stderr, "FAIL: System Info GPS icon expected DISCONNECTED after disconnect\n");
        return 1;
    }

    if (!shell_ui_open_app("app_obd2")) {
        fprintf(stderr, "FAIL: failed opening app_obd2\n");
        return 1;
    }
    run_frames(4);
    if (!app_obd2_is_running() || !ble_service_is_active() || !phone_sync_is_active() ||
        shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: app_obd2 start state invalid (run=%d ble=%d ps=%d col=%d)\n",
                (int)app_obd2_is_running(), (int)ble_service_is_active(),
                (int)phone_sync_is_active(), shell_ui_get_current_col());
        return 1;
    }
    if (shell_ui_get_focus_count() != 5) {
        fprintf(stderr, "FAIL: app_obd2 Dashboard expected 5 focus items got %d\n",
                shell_ui_get_focus_count());
        return 1;
    }
    /* Dynamic Island (item 0) -> Velocimetro (col 3) -> Dashboard (col 1) */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_current_col() != 3) {
        fprintf(stderr, "FAIL: Dynamic Island did not open Velocimetro (col=%d)\n", shell_ui_get_current_col());
        return 1;
    }
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (shell_ui_get_current_col() != 1) {
        fprintf(stderr, "FAIL: Velocimetro click did not return to Dashboard (col=%d)\n", shell_ui_get_current_col());
        return 1;
    }
    /* Consumo gauge (item 1): DOWN -> Dynamic Island (X=160), DOWN -> Voltagem (X=120), LEFT -> Consumo (X=40) */
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_DOWN);
    send_hid_key(HID_ACTION_LEFT);
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_obd2_get_priority() != OBD_PRIORITY_CONSUMPTION || shell_ui_get_current_col() != 2) {
        fprintf(stderr, "FAIL: Consumo gauge expected prio=1 col=2 got prio=%d col=%d\n",
                (int)app_obd2_get_priority(), shell_ui_get_current_col());
        return 1;
    }
    /* ACTION_B limpa prioridade */
    send_hid_key(HID_ACTION_ACTION_B);
    run_frames(1);
    if (app_obd2_get_priority() != OBD_PRIORITY_NONE) {
        fprintf(stderr, "FAIL: ACTION_B did not clear OBD priority\n");
        return 1;
    }
    /* Simulacao em Config. OBD2 + modal paginado SD + render de todas as paginas */
    shell_ui_push_subscreen(SHELL_SUBSCREEN_APP_SETTINGS);
    run_frames(2);
    if (!shell_ui_show_sd_files_modal(&(ui_sd_files_opts_t){ .title = "Logs no SD", .suffix_filter = NULL })) {
        fprintf(stderr, "FAIL: shell_ui_show_sd_files_modal failed\n");
        return 1;
    }
    run_frames(2);
    if (!shell_ui_is_sd_files_modal_open() || shell_ui_get_sd_files_modal_page_count() != 2 ||
        shell_ui_get_sd_files_modal_page() != 0) {
        fprintf(stderr, "FAIL: SD modal expected open 1/2 (got open=%d page=%d count=%d)\n",
                (int)shell_ui_is_sd_files_modal_open(),
                shell_ui_get_sd_files_modal_page(),
                shell_ui_get_sd_files_modal_page_count());
        return 1;
    }
    send_hid_key(HID_ACTION_PAGE_NEXT);
    run_frames(2);
    if (shell_ui_get_sd_files_modal_page() != 1) {
        fprintf(stderr, "FAIL: SD modal PAGE_NEXT expected page 1 got %d\n",
                shell_ui_get_sd_files_modal_page());
        return 1;
    }
    send_hid_key(HID_ACTION_BACK);
    run_frames(2);
    if (shell_ui_is_sd_files_modal_open()) {
        fprintf(stderr, "FAIL: SD modal BACK did not close modal\n");
        return 1;
    }
    app_obd2_set_sim_mode(true);
    if (!app_manager_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: app_obd2 sim mode must keep screen on\n");
        return 1;
    }
    shell_ui_pop_subscreen();
    run_frames(2);
    shell_ui_goto_col(1);
    run_frames(3);
    shell_ui_goto_col(2);
    run_frames(3);
    shell_ui_goto_col(3);
    run_frames(3);

    /* Verifica recepcao e exibicao da placa R-19 via payload 0xFF52 (6 campos -> 4 campos) */
    uint16_t r19_limit = 0U;
    uint16_t r19_radar = 0U;
    phone_sync_on_connection_changed(true);
    phone_sync_on_gps_payload("-15.793900,-47.882800,72.0,5.0,60,180", lv_tick_get());
    if (!phone_sync_get_speed_limit_now(&r19_limit, &r19_radar) || r19_limit != 60U || r19_radar != 180U) {
        fprintf(stderr, "FAIL: phone_sync R-19 expected 60/180 got %u/%u\n",
                (unsigned)r19_limit, (unsigned)r19_radar);
        return 1;
    }
    run_frames(5);
    shell_ui_goto_col(1);
    run_frames(5);
    phone_sync_on_gps_payload("-15.793900,-47.882800,55.0,5.0", lv_tick_get());
    if (phone_sync_get_speed_limit_now(&r19_limit, &r19_radar) || r19_limit != 0U) {
        fprintf(stderr, "FAIL: legacy 4-field GPS payload must clear R-19 limit (got %u)\n",
                (unsigned)r19_limit);
        return 1;
    }
    phone_sync_on_connection_changed(false);

    app_obd2_set_sim_mode(false);

    shell_ui_handle_home_button();
    run_frames(4);
    if (app_obd2_is_running() || ble_service_is_active() || phone_sync_is_active() || wifi_service_is_active()) {
        fprintf(stderr, "FAIL: exiting app_obd2 must release app and radios (run=%d ble=%d ps=%d wifi=%d)\n",
                (int)app_obd2_is_running(), (int)ble_service_is_active(),
                (int)phone_sync_is_active(), (int)wifi_service_is_active());
        return 1;
    }

    if (run_trackpad_e2e_test() != 0) {
        return 1;
    }

    if (run_portrait_e2e_test(disp) != 0) {
        return 1;
    }

    if (run_keyboard_and_wifi_e2e_test(disp) != 0) {
        return 1;
    }

    if (run_rotation_screen_e2e_test() != 0) {
        return 1;
    }

    if (run_twitch_e2e_test() != 0) {
        return 1;
    }

    if (run_youtube_e2e_test() != 0) {
        return 1;
    }

    /* Smoke test app_clock features (face toggle, stopwatch, timer flash/dismiss, manual time, SNTP) */
    clock_storage_reset_for_test();
    if (!shell_ui_open_app("app_clock")) {
        fprintf(stderr, "FAIL: app_clock feature test failed to open\n");
        return 1;
    }
    run_frames(2);
    if (app_clock_get_face_style() != CLOCK_FACE_DIGITAL) {
        fprintf(stderr, "FAIL: app_clock expected default Digital face\n");
        return 1;
    }
    app_clock_test_toggle_face();
    run_frames(2);
    if (app_clock_get_face_style() != CLOCK_FACE_ANALOG) {
        fprintf(stderr, "FAIL: app_clock failed switching to Analog face\n");
        return 1;
    }
    shell_ui_goto_col(2);
    run_frames(2);
    app_clock_test_toggle_stopwatch();
    app_manager_tick(1500);
    app_clock_test_lap_stopwatch();
    if (!app_clock_is_stopwatch_running() || app_clock_get_stopwatch_ms() < 1500) {
        fprintf(stderr, "FAIL: app_clock stopwatch failed\n");
        return 1;
    }
    app_clock_test_reset_stopwatch();
    if (app_clock_get_stopwatch_ms() != 0 || app_clock_is_stopwatch_running()) {
        fprintf(stderr, "FAIL: app_clock stopwatch reset failed\n");
        return 1;
    }
    shell_ui_goto_col(3);
    run_frames(2);
    app_clock_test_set_timer_sec(10);
    app_clock_test_toggle_timer();
    app_manager_tick(10000);
    run_frames(2);
    if (!app_clock_is_timer_finished() || !app_manager_wants_keep_screen_on()) {
        fprintf(stderr, "FAIL: app_clock timer finish/wake lock failed\n");
        return 1;
    }
    /* HID ENTER dismisses visual alarm */
    send_hid_key(HID_ACTION_ENTER);
    run_frames(2);
    if (app_clock_is_timer_finished()) {
        fprintf(stderr, "FAIL: app_clock HID ENTER did not dismiss timer alarm\n");
        return 1;
    }
    /* Manual offline time adjust + forced SNTP sync API */
    if (!clock_time_adjust_hm(1, 5)) {
        fprintf(stderr, "FAIL: clock_time_adjust_hm failed\n");
        return 1;
    }
    if (!wifi_service_request_sntp_sync_now() || !wifi_service_is_time_synced()) {
        fprintf(stderr, "FAIL: wifi_service_request_sntp_sync_now failed\n");
        return 1;
    }
    app_manager_tick(250);
    shell_ui_handle_home_button();
    run_frames(3);
    clock_storage_reset_for_test();

    /* Valida protocolo da ponte serial SuperMini (@BRIDGE -> phone_sync -> GPS/UI) */
    uint32_t bnow = lv_tick_get();
    if (pc_ble_bridge_feed_line("I (123) supermini_bench: ignore normal log", bnow)) {
        fprintf(stderr, "FAIL: bridge should ignore ordinary ESP_LOGI lines\n");
        return 1;
    }
    if (!pc_ble_bridge_feed_line("@BRIDGE CONN 1", bnow) || !phone_sync_is_connected()) {
        fprintf(stderr, "FAIL: bridge CONN 1 did not mark phone connected\n");
        return 1;
    }
    if (!pc_ble_bridge_feed_line("@BRIDGE TIME 1735264512", bnow)) {
        fprintf(stderr, "FAIL: bridge TIME failed to parse\n");
        return 1;
    }
    if (!pc_ble_bridge_feed_line("@BRIDGE GPS -23.5505,-46.6333,84.5,4.0", bnow)) {
        fprintf(stderr, "FAIL: bridge GPS failed to parse\n");
        return 1;
    }
    float bspd = 0.0f;
    if (phone_sync_get_gps_status(bnow) != PHONE_GPS_VALID ||
        !phone_sync_get_speed(bnow, &bspd) || bspd < 84.0f || bspd > 85.0f) {
        fprintf(stderr, "FAIL: bridge GPS speed unexpected (spd=%.1f)\n", bspd);
        return 1;
    }
    if (!pc_ble_bridge_feed_line("@BRIDGE CONN 0", bnow) ||
        phone_sync_is_connected() ||
        phone_sync_get_gps_status(bnow) != PHONE_GPS_DISCONNECTED) {
        fprintf(stderr, "FAIL: bridge CONN 0 did not clear phone/GPS state\n");
        return 1;
    }
    run_frames(2);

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
    printf("Setas / Enter / Esc   : Navegar foco / Confirmar / Voltar (HID)\n");
    printf("PageUp / PageDown     : Trocar pagina | H = Home | R = Rotacionar | T = Gatilho\n");
    printf("Android (sem ponte)   : P = Conectar/Desc | G = GPS Sim | W = Wake CAR_ON\n");
    printf("Ponte SuperMini BLE   : --bridge=COM4 (espelha AutoMonitor real no simulador)\n");
    printf("Joystick (XInput/WinMM): D-pad/Esq=Mover, A=Entrar, X=Voltar, LB/RB=Pag, Start=Home\n");
    printf("Window border drag    : Redimensionar em escala inteira (1x..6x)\n");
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
    const char *capture_dir = NULL;
    const char *bridge_port = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--smoke-test") == 0) {
            smoke_test = true;
        } else if (strncmp(argv[i], "--capture-portrait=", 19) == 0) {
            capture_dir = argv[i] + 19;
        } else if (strncmp(argv[i], "--bridge=", 9) == 0) {
            bridge_port = argv[i] + 9;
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
        .has_rotation_sensor = pc_mocks_has_rotation_sensor,
        .get_auto_rotation = pc_mocks_get_auto_rotation,
        .set_auto_rotation = pc_mocks_set_auto_rotation,
        .get_brightness = pc_mocks_get_brightness,
        .on_set_brightness = pc_mocks_set_brightness,
        .on_user_activity = NULL,
        .on_set_orientation = pc_cb_set_orientation,
        .get_multitouch = pc_cb_get_multitouch,
    };
    shell_ui_init(&ui_cfg);
    (void)app_manager_register(app_obd2_get_desc());
    (void)app_manager_register(app_trackpad_get_desc());
    (void)app_manager_register(app_clock_get_desc());
    (void)app_manager_register(app_twitch_get_desc());
    (void)app_manager_register(app_youtube_get_desc());
    shell_ui_refresh_launcher();
    pc_mocks_init(disp);

    if (capture_dir != NULL) {
        int rc = run_capture_portrait(capture_dir);
        pc_display_deinit();
        return rc;
    }

    if (smoke_test) {
        int rc = run_smoke_test(disp, zoom);
        pc_display_deinit();
        return rc;
    }

    pc_hid_input_init();
    if (bridge_port != NULL && bridge_port[0] != '\0') {
        (void)pc_ble_bridge_open(bridge_port);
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

    pc_hid_input_deinit();
    pc_ble_bridge_close();

    pc_display_deinit();
    return 0;
}
