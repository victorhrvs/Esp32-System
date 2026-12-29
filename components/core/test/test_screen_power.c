#include "unity.h"
#include "screen_power.h"
#include "ui_status_bar.h"

TEST_CASE("screen_power apaga por inatividade e respeita keep_screen_on", "[core]")
{
    TEST_ASSERT_TRUE(screen_power_evaluate(10000, 0, 30000, false, true));
    TEST_ASSERT_FALSE(screen_power_evaluate(30000, 0, 30000, false, true));
    TEST_ASSERT_TRUE(screen_power_evaluate(90000, 0, 30000, true, false));
}

TEST_CASE("screen_power lida com wraparound de uint32_t", "[core]")
{
    uint32_t last = 0xFFFFF000U;
    uint32_t now_before = last + 10000U;
    uint32_t now_after = last + 35000U;
    TEST_ASSERT_TRUE(screen_power_evaluate(now_before, last, 30000U, false, true));
    TEST_ASSERT_FALSE(screen_power_evaluate(now_after, last, 30000U, false, true));
}

TEST_CASE("screen_power nao apaga se last_activity_ms for mais recente que now_ms", "[core]")
{
    /* Regressao do bug visto no ESP32-C6: t=4435, s_last_activity_ms=4437 */
    TEST_ASSERT_TRUE(screen_power_evaluate(4435U, 4437U, 30000U, false, true));
    TEST_ASSERT_TRUE(screen_power_evaluate(0xFFFFFFFEU, 0x00000005U, 30000U, false, true));
}

TEST_CASE("screen_power_step pre-dim, nunca, keep_screen_on e limites de brilho", "[core]")
{
    screen_power_input_t in = {
        .now_ms = 19999U,
        .last_activity_ms = 0U,
        .timeout_ms = 30000U,
        .pre_dim_enabled = true,
        .sleep_mode = SCREEN_SLEEP_NONE,
        .configured_brightness = 70U,
        .keep_screen_on = false,
        .has_active_app = false,
        .radios_busy = false,
        .is_currently_on = true,
    };
    screen_power_output_t out = {0};

    /* Antes da janela de 10s */
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_ON, out.action);
    TEST_ASSERT_EQUAL_UINT8(70U, out.target_brightness);

    /* Inicio da janela de 10s: escurece para 15% */
    in.now_ms = 20000U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_DIM, out.action);
    TEST_ASSERT_EQUAL_UINT8(SCREEN_POWER_DIM_BRIGHTNESS_PCT, out.target_brightness);

    /* Se brilho configurado < 15%, mantem o configurado (nao aumenta brilho!) */
    in.configured_brightness = 8U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_DIM, out.action);
    TEST_ASSERT_EQUAL_UINT8(8U, out.target_brightness);

    /* Timeout de 15s usa janela curta de 5s */
    in.configured_brightness = 80U;
    in.timeout_ms = 15000U;
    in.now_ms = 9999U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_ON, out.action);
    TEST_ASSERT_EQUAL_UINT8(80U, out.target_brightness);
    in.now_ms = 10000U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_DIM, out.action);
    TEST_ASSERT_EQUAL_UINT8(15U, out.target_brightness);

    /* Pre-dim desligado mantem brilho cheio ate apagar */
    in.pre_dim_enabled = false;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_ON, out.action);
    TEST_ASSERT_EQUAL_UINT8(80U, out.target_brightness);

    /* Timeout 0 (Nunca) e keep_screen_on nunca escurecem nem apagam */
    in.pre_dim_enabled = true;
    in.timeout_ms = 0U;
    in.now_ms = 900000U;
    in.sleep_mode = SCREEN_SLEEP_DEEP;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_ON, out.action);
    TEST_ASSERT_EQUAL_UINT8(80U, out.target_brightness);

    in.timeout_ms = 15000U;
    in.keep_screen_on = true;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_ON, out.action);
    TEST_ASSERT_EQUAL_UINT8(80U, out.target_brightness);
}

TEST_CASE("screen_power_step modos sleep, grace period, fallback com app e radios", "[core]")
{
    screen_power_input_t in = {
        .now_ms = 30000U,
        .last_activity_ms = 0U,
        .timeout_ms = 30000U,
        .pre_dim_enabled = true,
        .sleep_mode = SCREEN_SLEEP_NONE,
        .configured_brightness = 60U,
        .keep_screen_on = false,
        .has_active_app = false,
        .radios_busy = false,
        .is_currently_on = true,
    };
    screen_power_output_t out = {0};

    /* Apenas tela */
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_OFF, out.action);
    TEST_ASSERT_EQUAL_UINT8(0U, out.target_brightness);

    /* Light sleep sem radios -> LIGHT_SLEEP */
    in.sleep_mode = SCREEN_SLEEP_LIGHT;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_LIGHT_SLEEP, out.action);

    /* Radios ativos bloqueiam Light e Deep Sleep */
    in.radios_busy = true;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_OFF, out.action);
    in.sleep_mode = SCREEN_SLEEP_DEEP;
    in.now_ms = 50000U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_OFF, out.action);

    /* Deep sleep sem app: espera +10s com tela apagada */
    in.radios_busy = false;
    in.now_ms = 39999U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_OFF, out.action);
    in.now_ms = 40000U;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_DEEP_SLEEP, out.action);

    /* Deep sleep com app aberto faz fallback para LIGHT_SLEEP */
    in.has_active_app = true;
    screen_power_step(&in, &out);
    TEST_ASSERT_EQUAL(SCREEN_POWER_ACT_LIGHT_SLEEP, out.action);
}

TEST_CASE("ui_status_bar converte tensao da bateria com clamp", "[core]")
{
    TEST_ASSERT_EQUAL_INT(0, ui_status_bar_voltage_to_pct(0.0f));
    TEST_ASSERT_EQUAL_INT(0, ui_status_bar_voltage_to_pct(3.30f));
    TEST_ASSERT_EQUAL_INT(50, ui_status_bar_voltage_to_pct(3.75f));
    TEST_ASSERT_EQUAL_INT(100, ui_status_bar_voltage_to_pct(4.20f));
    TEST_ASSERT_EQUAL_INT(100, ui_status_bar_voltage_to_pct(4.50f));
}
