#include <string.h>
#include "unity.h"
#include "app_trackpad.h"
#include "trackpad_engine.h"
#include "trackpad_storage.h"
#include "ble_service.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

static void init_default_eng(trackpad_engine_t *eng)
{
    trackpad_engine_cfg_t cfg = {
        .disp_w = 320,
        .disp_h = 172,
        .pin_bars = false,
        .cursor_sens_x10 = 15U,
        .natural_scroll = true,
        .scroll_speed = 3U,
    };
    trackpad_engine_init(eng, &cfg);
}

TEST_CASE("trackpad_engine trata NULL e movimento relativo com clamp", "[app_trackpad]")
{
    trackpad_engine_t eng;
    trackpad_engine_out_t out;
    init_default_eng(&eng);

    trackpad_engine_step(NULL, NULL, 0, &out);
    trackpad_engine_step(&eng, NULL, 0, NULL);

    /* 1 dedo toca e arrasta */
    app_multitouch_state_t mt = {.count = 1, .x = {100, 0}, .y = {86, 0}};
    trackpad_engine_step(&eng, &mt, 100, &out);
    TEST_ASSERT_FALSE(out.has_report);
    TEST_ASSERT_TRUE(out.touch_active);

    mt.x[0] = 112;
    mt.y[0] = 80;
    trackpad_engine_step(&eng, &mt, 116, &out);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_TRUE(out.dx > 12);
    TEST_ASSERT_TRUE(out.dy < -6);

    /* Salto extremo deve sofrer clamp em [-127, 127] */
    mt.x[0] = 310;
    mt.y[0] = 10;
    trackpad_engine_step(&eng, &mt, 132, &out);
    TEST_ASSERT_EQUAL_INT(127, out.dx);
    TEST_ASSERT_TRUE(out.dy <= -100 && out.dy >= -127);
}

TEST_CASE("trackpad_engine tap curto, duplo-tap drag e soltura", "[app_trackpad]")
{
    trackpad_engine_t eng;
    trackpad_engine_out_t out;
    init_default_eng(&eng);

    /* Tap curto -> clique esquerdo */
    app_multitouch_state_t down = {.count = 1, .x = {160, 0}, .y = {86, 0}};
    app_multitouch_state_t up = {.count = 0};
    trackpad_engine_step(&eng, &down, 1000, &out);
    TEST_ASSERT_EQUAL_HEX8(0, out.buttons);

    trackpad_engine_step(&eng, &up, 1100, &out);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_EQUAL_HEX8(TRACKPAD_BTN_LEFT, out.buttons);

    /* Frame seguinte libera pulso */
    trackpad_engine_step(&eng, &up, 1116, &out);
    TEST_ASSERT_EQUAL_HEX8(0, out.buttons);

    /* Segundo toque dentro de 300ms ativa drag-lock */
    trackpad_engine_step(&eng, &down, 1250, &out);
    TEST_ASSERT_EQUAL_HEX8(TRACKPAD_BTN_LEFT, out.buttons);

    down.x[0] = 190;
    trackpad_engine_step(&eng, &down, 1300, &out);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_EQUAL_HEX8(TRACKPAD_BTN_LEFT, out.buttons);
    TEST_ASSERT_TRUE(out.dx > 0);

    trackpad_engine_step(&eng, &up, 1350, &out);
    TEST_ASSERT_EQUAL_HEX8(0, out.buttons);
}

TEST_CASE("trackpad_engine hold 1.5s revela barras independentes e 2s oculta", "[app_trackpad]")
{
    trackpad_engine_t eng;
    trackpad_engine_out_t out;
    init_default_eng(&eng);

    app_multitouch_state_t top = {.count = 1, .x = {160, 0}, .y = {10, 0}};
    app_multitouch_state_t up = {.count = 0};

    trackpad_engine_step(&eng, &top, 1000, &out);
    TEST_ASSERT_FALSE(out.top_bar_visible);
    TEST_ASSERT_FALSE(out.bottom_bar_visible);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.top_hold_progress);

    /* 300ms ainda sem barra de progresso */
    trackpad_engine_step(&eng, &top, 1300, &out);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.top_hold_progress);

    /* 900ms -> ~50% de progresso */
    trackpad_engine_step(&eng, &top, 1900, &out);
    TEST_ASSERT_TRUE(out.top_hold_progress > 0.45f && out.top_hold_progress < 0.55f);
    TEST_ASSERT_FALSE(out.top_bar_visible);

    /* 1499ms -> ainda oculta */
    trackpad_engine_step(&eng, &top, 2499, &out);
    TEST_ASSERT_FALSE(out.top_bar_visible);

    /* 1500ms -> apenas barra superior visivel */
    trackpad_engine_step(&eng, &top, 2500, &out);
    TEST_ASSERT_TRUE(out.top_bar_visible);
    TEST_ASSERT_FALSE(out.bottom_bar_visible);

    /* Solta sem emitir clique esquerdo */
    trackpad_engine_step(&eng, &up, 2600, &out);
    TEST_ASSERT_EQUAL_HEX8(0, out.buttons);

    /* 1999ms apos soltar -> ainda visivel */
    trackpad_engine_step(&eng, &up, 4599, &out);
    TEST_ASSERT_TRUE(out.top_bar_visible);

    /* Interacao reinicia janela de 2s */
    trackpad_engine_notify_bar_interaction(&eng, TRACKPAD_EDGE_TOP, 4500);
    trackpad_engine_step(&eng, &up, 6499, &out);
    TEST_ASSERT_TRUE(out.top_bar_visible);
    trackpad_engine_step(&eng, &up, 6500, &out);
    TEST_ASSERT_FALSE(out.top_bar_visible);

    /* Movimento > 10px cancela hold antes de 1.5s */
    app_multitouch_state_t bot = {.count = 1, .x = {160, 0}, .y = {160, 0}};
    trackpad_engine_step(&eng, &bot, 7000, &out);
    bot.y[0] = 140; /* dy = -20px */
    trackpad_engine_step(&eng, &bot, 7500, &out);
    trackpad_engine_step(&eng, &bot, 8600, &out);
    TEST_ASSERT_FALSE(out.bottom_bar_visible);
    trackpad_engine_step(&eng, &up, 8620, &out);

    /* Wraparound uint32_t na borda inferior */
    uint32_t t0 = 0xFFFFF800U;
    bot.y[0] = 160;
    trackpad_engine_step(&eng, &bot, t0, &out);
    trackpad_engine_step(&eng, &bot, t0 + 1500U, &out);
    TEST_ASSERT_TRUE(out.bottom_bar_visible);
    TEST_ASSERT_FALSE(out.top_bar_visible);
    trackpad_engine_step(&eng, &up, t0 + 1520U, &out);
    trackpad_engine_step(&eng, &up, t0 + 1520U + 1999U, &out);
    TEST_ASSERT_TRUE(out.bottom_bar_visible);
    trackpad_engine_step(&eng, &up, t0 + 1520U + 2000U, &out);
    TEST_ASSERT_FALSE(out.bottom_bar_visible);
}

TEST_CASE("trackpad_engine pin_bars, botao ESQ + 2o dedo e 2 dedos scroll/tap", "[app_trackpad]")
{
    trackpad_engine_t eng;
    trackpad_engine_out_t out;
    init_default_eng(&eng);

    trackpad_engine_cfg_t pinned = eng.cfg;
    pinned.pin_bars = true;
    trackpad_engine_update_cfg(&eng, &pinned, 100);
    app_multitouch_state_t none = {.count = 0};
    trackpad_engine_step(&eng, &none, 10000, &out);
    TEST_ASSERT_TRUE(out.top_bar_visible);
    TEST_ASSERT_TRUE(out.bottom_bar_visible);

    /* Segurar ESQ + mover dedo na area do pad */
    trackpad_engine_set_bar_button(&eng, TRACKPAD_BTN_LEFT, true, 10100);
    app_multitouch_state_t drag = {.count = 1, .x = {100, 0}, .y = {86, 0}};
    trackpad_engine_step(&eng, &drag, 10116, &out);
    drag.x[0] = 115;
    trackpad_engine_step(&eng, &drag, 10132, &out);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_EQUAL_HEX8(TRACKPAD_BTN_LEFT, out.buttons);
    TEST_ASSERT_TRUE(out.dx > 0);
    trackpad_engine_set_bar_button(&eng, TRACKPAD_BTN_LEFT, false, 10150);

    /* Desfixar arma janela de 2s */
    pinned.pin_bars = false;
    trackpad_engine_update_cfg(&eng, &pinned, 11000);
    trackpad_engine_step(&eng, &none, 12999, &out);
    TEST_ASSERT_TRUE(out.top_bar_visible);
    TEST_ASSERT_TRUE(out.bottom_bar_visible);
    trackpad_engine_step(&eng, &none, 13000, &out);
    TEST_ASSERT_FALSE(out.top_bar_visible);
    TEST_ASSERT_FALSE(out.bottom_bar_visible);

    /* 2 dedos tap -> clique direito */
    app_multitouch_state_t f2 = {.count = 2, .x = {120, 160}, .y = {86, 86}};
    trackpad_engine_step(&eng, &f2, 14000, &out);
    trackpad_engine_step(&eng, &none, 14120, &out);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_EQUAL_HEX8(TRACKPAD_BTN_RIGHT, out.buttons);
    trackpad_engine_step(&eng, &none, 14136, &out);

    /* 2 dedos scroll natural vs classico */
    eng.cfg.natural_scroll = true;
    eng.cfg.scroll_speed = 5U;
    f2.y[0] = 100; f2.y[1] = 100;
    trackpad_engine_step(&eng, &f2, 15000, &out);
    f2.y[0] = 80; f2.y[1] = 80; /* dy = -20 -> natural wheel < 0 */
    trackpad_engine_step(&eng, &f2, 15032, &out);
    TEST_ASSERT_TRUE(out.wheel < 0);
    trackpad_engine_step(&eng, &none, 15050, &out);

    eng.cfg.natural_scroll = false;
    f2.y[0] = 100; f2.y[1] = 100;
    trackpad_engine_step(&eng, &f2, 15100, &out);
    f2.y[0] = 80; f2.y[1] = 80; /* dy = -20 -> classico wheel > 0 */
    trackpad_engine_step(&eng, &f2, 15132, &out);
    TEST_ASSERT_TRUE(out.wheel > 0);
}

TEST_CASE("trackpad_storage clamp, addr static random e limite de peers", "[app_trackpad]")
{
    trackpad_storage_reset_for_test();

    TEST_ASSERT_EQUAL_UINT8(TRACKPAD_SENS_MIN_X10, trackpad_storage_clamp_sens(0));
    TEST_ASSERT_EQUAL_UINT8(TRACKPAD_SENS_MAX_X10, trackpad_storage_clamp_sens(99));
    TEST_ASSERT_EQUAL_UINT8(TRACKPAD_SCROLL_SPD_MIN, trackpad_storage_clamp_scroll_speed(-1));
    TEST_ASSERT_EQUAL_UINT8(TRACKPAD_SCROLL_SPD_MAX, trackpad_storage_clamp_scroll_speed(10));
    TEST_ASSERT_EQUAL_INT(APP_ORIENTATION_SYSTEM, trackpad_storage_sanitize_orientation(99));
    TEST_ASSERT_EQUAL_INT(APP_ORIENTATION_LANDSCAPE, trackpad_storage_sanitize_orientation(APP_ORIENTATION_LANDSCAPE));

    uint8_t addr[6] = {0};
    TEST_ASSERT_TRUE(trackpad_storage_get_ble_addr(addr));
    TEST_ASSERT_EQUAL_HEX8(0xC0, addr[5] & 0xC0);

    uint8_t m[6] = {1, 2, 3, 4, 5, 0};
    for (int i = 0; i < TRACKPAD_MAX_PEERS; i++) {
        m[5] = (uint8_t)(i + 1);
        TEST_ASSERT_TRUE(trackpad_storage_add_peer(m, 0));
    }
    /* N+1 rejeitado */
    m[5] = 0xAA;
    TEST_ASSERT_FALSE(trackpad_storage_add_peer(m, 0));

    ble_peer_addr_t peers[TRACKPAD_MAX_PEERS];
    TEST_ASSERT_EQUAL_INT(TRACKPAD_MAX_PEERS, trackpad_storage_load_peers(peers, TRACKPAD_MAX_PEERS));
    TEST_ASSERT_TRUE(trackpad_storage_clear_peers());
    TEST_ASSERT_EQUAL_INT(0, trackpad_storage_load_peers(peers, TRACKPAD_MAX_PEERS));
    trackpad_storage_reset_for_test();
}

TEST_CASE("app_trackpad ciclo de vida inicia e encerra modo BLE exclusivo", "[app_trackpad]")
{
    ble_service_reset_for_test();
    trackpad_storage_reset_for_test();

    const app_desc_t *desc = app_trackpad_get_desc();
    TEST_ASSERT_NOT_NULL(desc);
    TEST_ASSERT_EQUAL_STRING("app_trackpad", desc->id);
    TEST_ASSERT_TRUE(desc->capture_touch_gestures);
    TEST_ASSERT_EQUAL_UINT8(1, desc->page_count);
    TEST_ASSERT_FALSE(desc->wants_keep_screen_on());

    TEST_ASSERT_TRUE(desc->on_start(NULL));
    TEST_ASSERT_TRUE(app_trackpad_is_running());
    TEST_ASSERT_TRUE(ble_service_hid_mouse_is_active());

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    bool adv_ok = false;
    for (int i = 0; i < 40; i++) {
        if (ble_service_is_advertising()) {
            adv_ok = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    TEST_ASSERT_TRUE(adv_ok);
#endif

    desc->on_stop();
    TEST_ASSERT_FALSE(app_trackpad_is_running());
    TEST_ASSERT_FALSE(ble_service_hid_mouse_is_active());
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    TEST_ASSERT_FALSE(ble_service_is_advertising());
#endif

    trackpad_storage_reset_for_test();
    ble_service_reset_for_test();
}

TEST_CASE("trackpad_engine edge scroll funciona em paisagem e retrato e respeita toggle", "[app_trackpad]")
{
    trackpad_engine_t eng;
    trackpad_engine_out_t out;

    /* 1. Paisagem 320x172: faixa direita = 28px (x >= 292) */
    TEST_ASSERT_EQUAL_INT(28, trackpad_engine_edge_scroll_width(320, true));
    TEST_ASSERT_EQUAL_INT(24, trackpad_engine_edge_scroll_width(172, true));
    TEST_ASSERT_EQUAL_INT(0, trackpad_engine_edge_scroll_width(320, false));

    trackpad_engine_cfg_t cfg = {
        .disp_w = 320,
        .disp_h = 172,
        .pin_bars = false,
        .cursor_sens_x10 = 15U,
        .natural_scroll = true,
        .edge_scroll = true,
        .scroll_speed = 3U,
    };
    trackpad_engine_init(&eng, &cfg);

    app_multitouch_state_t edge_down = {.count = 1, .x = {305, 0}, .y = {120, 0}};
    app_multitouch_state_t up = {.count = 0};
    trackpad_engine_step(&eng, &edge_down, 100, &out);
    TEST_ASSERT_TRUE(out.edge_scroll_active);
    TEST_ASSERT_FALSE(out.has_report);

    /* Arrastar p/ cima com natural_scroll=true -> wheel < 0 e dx==dy==0 */
    edge_down.y[0] = 60;
    trackpad_engine_step(&eng, &edge_down, 130, &out);
    TEST_ASSERT_TRUE(out.edge_scroll_active);
    TEST_ASSERT_TRUE(out.has_report);
    TEST_ASSERT_EQUAL_INT(0, out.dx);
    TEST_ASSERT_EQUAL_INT(0, out.dy);
    TEST_ASSERT_TRUE(out.wheel < 0);

    /* Soltura na faixa NAO dispara clique esquerdo */
    trackpad_engine_step(&eng, &up, 160, &out);
    TEST_ASSERT_EQUAL_HEX8(0, out.buttons);

    /* 2. Retrato 172x320: faixa direita = 24px (x >= 148) */
    cfg.disp_w = 172;
    cfg.disp_h = 320;
    cfg.natural_scroll = false;
    trackpad_engine_init(&eng, &cfg);
    app_multitouch_state_t p_down = {.count = 1, .x = {160, 0}, .y = {200, 0}};
    trackpad_engine_step(&eng, &p_down, 200, &out);
    TEST_ASSERT_TRUE(out.edge_scroll_active);
    p_down.y[0] = 140;
    trackpad_engine_step(&eng, &p_down, 230, &out);
    TEST_ASSERT_TRUE(out.wheel > 0); /* natural_scroll=false -> inverte sinal */
    TEST_ASSERT_EQUAL_INT(0, out.dx);
    trackpad_engine_step(&eng, &up, 260, &out);

    /* 3. Comecar fora da faixa e arrastar p/ dentro continua movendo cursor */
    app_multitouch_state_t main_drag = {.count = 1, .x = {100, 0}, .y = {160, 0}};
    trackpad_engine_step(&eng, &main_drag, 300, &out);
    TEST_ASSERT_FALSE(out.edge_scroll_active);
    main_drag.x[0] = 160;
    trackpad_engine_step(&eng, &main_drag, 330, &out);
    TEST_ASSERT_FALSE(out.edge_scroll_active);
    TEST_ASSERT_TRUE(out.dx > 0);
    TEST_ASSERT_EQUAL_INT(0, out.wheel);
    trackpad_engine_step(&eng, &up, 360, &out);

    /* 4. Desativado: faixa direita vira area normal de cursor */
    cfg.edge_scroll = false;
    trackpad_engine_init(&eng, &cfg);
    app_multitouch_state_t d_down = {.count = 1, .x = {160, 0}, .y = {160, 0}};
    trackpad_engine_step(&eng, &d_down, 400, &out);
    TEST_ASSERT_FALSE(out.edge_scroll_active);
    d_down.y[0] = 120;
    trackpad_engine_step(&eng, &d_down, 430, &out);
    TEST_ASSERT_FALSE(out.edge_scroll_active);
    TEST_ASSERT_TRUE(out.dy < 0);
    TEST_ASSERT_EQUAL_INT(0, out.wheel);

    /* 5. Persistencia de edge_scroll em trackpad_storage */
    trackpad_storage_reset_for_test();
    trackpad_config_t sc;
    TEST_ASSERT_TRUE(trackpad_storage_load_config(&sc));
    TEST_ASSERT_TRUE(sc.edge_scroll);
    sc.edge_scroll = false;
    TEST_ASSERT_TRUE(trackpad_storage_save_config(&sc));
    TEST_ASSERT_TRUE(trackpad_storage_load_config(&sc));
    TEST_ASSERT_FALSE(sc.edge_scroll);
    trackpad_storage_reset_for_test();
}
