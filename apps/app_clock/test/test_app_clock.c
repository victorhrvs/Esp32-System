#include <string.h>
#include "unity.h"
#include "app_clock.h"
#include "clock_logic.h"
#include "clock_storage.h"

static int s_activity_hits = 0;
static void mock_notify_activity(void) { s_activity_hits++; }

TEST_CASE("app_clock ciclo de vida, tick e wake lock", "[app_clock]")
{
    clock_storage_reset_for_test();
    s_activity_hits = 0;

    const app_desc_t *desc = app_clock_get_desc();
    TEST_ASSERT_NOT_NULL(desc);
    TEST_ASSERT_EQUAL_STRING("app_clock", desc->id);
    TEST_ASSERT_EQUAL_UINT8(3, desc->page_count);
    TEST_ASSERT_FALSE(app_clock_is_running());

    app_runtime_api_t api = { .notify_activity = mock_notify_activity };
    TEST_ASSERT_TRUE(desc->on_start(&api));
    TEST_ASSERT_TRUE(app_clock_is_running());
    TEST_ASSERT_TRUE(desc->wants_keep_screen_on());
    TEST_ASSERT_EQUAL_UINT32(0, app_clock_get_tick_count());

    desc->on_periodic_tick(250);
    desc->on_periodic_tick(250);
    TEST_ASSERT_EQUAL_UINT32(2, app_clock_get_tick_count());

    /* Timer rodando ate zerar acorda tela e ativa finished */
    app_clock_test_set_timer_sec(10);
    app_clock_test_toggle_timer();
    desc->on_periodic_tick(10000);
    TEST_ASSERT_TRUE(app_clock_is_timer_finished());
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, s_activity_hits);

    app_clock_test_dismiss_timer();
    TEST_ASSERT_FALSE(app_clock_is_timer_finished());
    TEST_ASSERT_EQUAL_UINT32(10000, app_clock_get_timer_remaining_ms());

    desc->on_stop();
    TEST_ASSERT_FALSE(app_clock_is_running());
    TEST_ASSERT_EQUAL_UINT32(0, app_clock_get_tick_count());
    clock_storage_reset_for_test();
}

TEST_CASE("clock_logic formata hora 24h/12h, segundos e data PT-BR", "[app_clock]")
{
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = 126; /* 2026 */
    t.tm_mon = 11;   /* Dez */
    t.tm_mday = 30;
    t.tm_wday = 3;   /* Qua */
    t.tm_hour = 0;
    t.tm_min = 5;
    t.tm_sec = 9;

    char hm[12], sec[8], ampm[8], date_buf[32];
    clock_format_time(&t, true, true, hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
    TEST_ASSERT_EQUAL_STRING("00:05", hm);
    TEST_ASSERT_EQUAL_STRING(":09", sec);
    TEST_ASSERT_EQUAL_STRING("", ampm);

    /* Meia-noite em 12h -> 12:05 AM */
    clock_format_time(&t, false, false, hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
    TEST_ASSERT_EQUAL_STRING("12:05", hm);
    TEST_ASSERT_EQUAL_STRING("", sec);
    TEST_ASSERT_EQUAL_STRING("AM", ampm);

    /* Meio-dia e tarde em 12h */
    t.tm_hour = 12;
    clock_format_time(&t, false, true, hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
    TEST_ASSERT_EQUAL_STRING("12:05", hm);
    TEST_ASSERT_EQUAL_STRING("PM", ampm);

    t.tm_hour = 15;
    clock_format_time(&t, false, true, hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
    TEST_ASSERT_EQUAL_STRING("03:05", hm);
    TEST_ASSERT_EQUAL_STRING("PM", ampm);

    clock_format_date_ptbr(&t, date_buf, sizeof(date_buf));
    TEST_ASSERT_EQUAL_STRING("Qua, 30 Dez 2026", date_buf);
}

TEST_CASE("clock_logic calcula ponteiros do relogio analogico", "[app_clock]")
{
    clock_hands_pts_t p;

    /* 12:00:00 -> todos para cima (cx, cy - r) */
    clock_calc_hands(12, 0, 0, 60, 60, 30, 40, 50, &p);
    TEST_ASSERT_EQUAL_INT(60, p.hx); TEST_ASSERT_EQUAL_INT(30, p.hy);
    TEST_ASSERT_EQUAL_INT(60, p.mx); TEST_ASSERT_EQUAL_INT(20, p.my);
    TEST_ASSERT_EQUAL_INT(60, p.sx); TEST_ASSERT_EQUAL_INT(10, p.sy);

    /* 03:00:00 -> hora para direita */
    clock_calc_hands(3, 0, 15, 60, 60, 30, 40, 50, &p);
    TEST_ASSERT_EQUAL_INT(90, p.hx); TEST_ASSERT_EQUAL_INT(60, p.hy);
    TEST_ASSERT_EQUAL_INT(110, p.sx); TEST_ASSERT_EQUAL_INT(60, p.sy);

    /* 06:00:00 -> hora para baixo */
    clock_calc_hands(6, 0, 30, 60, 60, 30, 40, 50, &p);
    TEST_ASSERT_EQUAL_INT(60, p.hx); TEST_ASSERT_EQUAL_INT(90, p.hy);
    TEST_ASSERT_EQUAL_INT(60, p.sy - 50);

    /* 09:00:00 -> hora para esquerda */
    clock_calc_hands(9, 0, 45, 60, 60, 30, 40, 50, &p);
    TEST_ASSERT_EQUAL_INT(30, p.hx); TEST_ASSERT_EQUAL_INT(60, p.hy);
    TEST_ASSERT_EQUAL_INT(10, p.sx); TEST_ASSERT_EQUAL_INT(60, p.sy);

    /* 12:30:00 -> hora entre 12 e 1 (15 deg), minuto para baixo */
    clock_calc_hands(12, 30, 0, 60, 60, 30, 40, 50, &p);
    TEST_ASSERT_GREATER_THAN_INT(60, p.hx);
    TEST_ASSERT_LESS_THAN_INT(60, p.hy);
    TEST_ASSERT_EQUAL_INT(60, p.mx); TEST_ASSERT_EQUAL_INT(100, p.my);
}

TEST_CASE("clock_logic cronometro: play, tick, pause, 4 voltas (janela 3) e formato", "[app_clock]")
{
    clock_stopwatch_t sw;
    clock_sw_reset(&sw);
    TEST_ASSERT_FALSE(sw.running);
    TEST_ASSERT_FALSE(clock_sw_lap(&sw)); /* zero nao registra volta */

    clock_sw_toggle(&sw);
    clock_sw_tick(&sw, 1200);
    TEST_ASSERT_TRUE(clock_sw_lap(&sw));
    clock_sw_tick(&sw, 1000);
    TEST_ASSERT_TRUE(clock_sw_lap(&sw));
    clock_sw_tick(&sw, 1000);
    TEST_ASSERT_TRUE(clock_sw_lap(&sw));
    clock_sw_tick(&sw, 1000);
    TEST_ASSERT_TRUE(clock_sw_lap(&sw));

    TEST_ASSERT_EQUAL_UINT8(CLOCK_MAX_LAPS, sw.lap_count);
    TEST_ASSERT_EQUAL_UINT32(4, sw.lap_nums[0]);
    TEST_ASSERT_EQUAL_UINT32(4200, sw.laps_ms[0]);
    TEST_ASSERT_EQUAL_UINT32(2, sw.lap_nums[2]);

    clock_sw_toggle(&sw);
    clock_sw_tick(&sw, 5000);
    TEST_ASSERT_EQUAL_UINT32(4200, sw.elapsed_ms);

    char buf[16];
    clock_sw_format(65400, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("01:05.4", buf);
    clock_sw_format(3661000, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("1:01:01", buf);

    clock_sw_reset(&sw);
    TEST_ASSERT_EQUAL_UINT32(0, sw.elapsed_ms);
    TEST_ASSERT_EQUAL_UINT8(0, sw.lap_count);
}

TEST_CASE("clock_logic temporizador: limites, fim, piscada e dismiss", "[app_clock]")
{
    clock_timer_t tmr;
    clock_tmr_init(&tmr, 5); /* abaixo do minimo -> 10s */
    TEST_ASSERT_EQUAL_UINT32(10000, tmr.duration_ms);
    clock_tmr_set_duration_sec(&tmr, 99999); /* acima do maximo -> 5999s */
    TEST_ASSERT_EQUAL_UINT32(5999000, tmr.duration_ms);

    clock_tmr_set_duration_sec(&tmr, 60);
    clock_tmr_adjust_sec(&tmr, -120);
    TEST_ASSERT_EQUAL_UINT32(10000, tmr.duration_ms);
    TEST_ASSERT_EQUAL_UINT8(100, clock_tmr_progress_pct(&tmr));

    char buf[16];
    clock_tmr_format(tmr.remaining_ms, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("00:10", buf);

    clock_tmr_toggle(&tmr);
    TEST_ASSERT_FALSE(clock_tmr_tick(&tmr, 4000));
    TEST_ASSERT_EQUAL_UINT8(60, clock_tmr_progress_pct(&tmr));

    /* Atinge zero -> retorna true na transicao */
    TEST_ASSERT_TRUE(clock_tmr_tick(&tmr, 6000));
    TEST_ASSERT_TRUE(tmr.finished);
    TEST_ASSERT_TRUE(tmr.flash_phase);
    clock_tmr_format(tmr.remaining_ms, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("00:00", buf);

    /* Piscada alterna a cada 500 ms */
    TEST_ASSERT_FALSE(clock_tmr_tick(&tmr, 500));
    TEST_ASSERT_FALSE(tmr.flash_phase);
    TEST_ASSERT_FALSE(clock_tmr_tick(&tmr, 500));
    TEST_ASSERT_TRUE(tmr.flash_phase);

    /* Dismiss restaura duracao configurada */
    clock_tmr_dismiss_alarm(&tmr);
    TEST_ASSERT_FALSE(tmr.finished);
    TEST_ASSERT_EQUAL_UINT32(10000, tmr.remaining_ms);
}

TEST_CASE("clock_storage persistencia, sanitizacao e ajuste manual de epoch", "[app_clock]")
{
    clock_storage_reset_for_test();

    clock_prefs_t p;
    (void)clock_storage_load_prefs(&p);
    TEST_ASSERT_EQUAL_UINT8(CLOCK_FACE_DIGITAL, p.face_style);
    TEST_ASSERT_TRUE(p.use_24h);
    TEST_ASSERT_TRUE(p.show_seconds);
    TEST_ASSERT_TRUE(p.keep_screen_on);

    p.face_style = 99; /* invalido */
    p.theme = 77;      /* invalido */
    TEST_ASSERT_TRUE(clock_storage_save_prefs(&p));

    clock_prefs_t loaded;
    TEST_ASSERT_TRUE(clock_storage_load_prefs(&loaded));
    TEST_ASSERT_EQUAL_UINT8(CLOCK_FACE_DIGITAL, loaded.face_style);
    TEST_ASSERT_EQUAL_UINT8(CLOCK_THEME_CYAN, loaded.theme);

    /* Ajuste manual a partir de epoch pre-2026 parte do piso valido */
    int64_t adj = clock_adjust_epoch_hm(100, 2, 15);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(CLOCK_MIN_VALID_EPOCH + 2 * 3600 + 15 * 60), (uint32_t)adj);
    int64_t clamped = clock_adjust_epoch_hm(CLOCK_MIN_VALID_EPOCH + 60, -2, 0);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)CLOCK_MIN_VALID_EPOCH, (uint32_t)clamped);

    clock_storage_reset_for_test();
}
