#include "unity.h"
#include "screen_power.h"
#include "power_guard.h"
#include "power_telemetry.h"
#include "ui_status_bar.h"
#include <string.h>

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
    TEST_ASSERT_EQUAL_INT(15, ui_status_bar_voltage_to_pct(3.60f));
    TEST_ASSERT_EQUAL_INT(50, ui_status_bar_voltage_to_pct(3.75f));
    TEST_ASSERT_EQUAL_INT(82, ui_status_bar_voltage_to_pct(3.95f));
    TEST_ASSERT_EQUAL_INT(100, ui_status_bar_voltage_to_pct(4.20f));
    TEST_ASSERT_EQUAL_INT(100, ui_status_bar_voltage_to_pct(4.50f));

    /* Curva LiPo 1S deve ser monotonicamente crescente */
    int prev = -1;
    for (float v = 3.25f; v <= 4.25f; v += 0.05f) {
        int pct = ui_status_bar_voltage_to_pct(v);
        TEST_ASSERT_TRUE(pct >= prev);
        prev = pct;
    }
}

TEST_CASE("power_guard protege bateria baixa, temperatura, histerese, OTA e USB-only", "[core]")
{
    power_guard_state_t st;
    power_guard_output_t out;
    power_guard_init(&st);

    /* USB-only / pino flutuante (< 2.0 V) nunca dispara aviso nem corte */
    power_guard_input_t in = {
        .now_ms = 1000U,
        .has_battery = true,
        .battery_voltage_v = 0.0f,
        .battery_charging = false,
        .has_temp = true,
        .chip_temp_c = 40.0f,
        .ota_busy = false,
    };
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.low_bat_warn);
    TEST_ASSERT_FALSE(out.request_deep_sleep);
    TEST_ASSERT_EQUAL_UINT8(100U, out.max_brightness_pct);

    in.battery_voltage_v = 1.50f;
    in.now_ms = 20000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.low_bat_warn);
    TEST_ASSERT_FALSE(out.request_deep_sleep);

    /* Aviso e histerese de bateria baixa: entra <= 3.45 V, sai >= 3.55 V */
    in.battery_voltage_v = 3.46f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.low_bat_warn);
    TEST_ASSERT_EQUAL_UINT8(100U, out.max_brightness_pct);

    in.battery_voltage_v = 3.45f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.low_bat_warn);
    TEST_ASSERT_EQUAL_UINT8(40U, out.max_brightness_pct);

    in.battery_voltage_v = 3.54f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.low_bat_warn);
    TEST_ASSERT_EQUAL_UINT8(40U, out.max_brightness_pct);

    in.battery_voltage_v = 3.55f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.low_bat_warn);
    TEST_ASSERT_EQUAL_UINT8(100U, out.max_brightness_pct);

    /* Debounce critico 3.30 V por 10 s (com wraparound uint32_t) */
    in.battery_voltage_v = 3.30f;
    in.now_ms = 0xFFFFF000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);

    in.now_ms = 0xFFFFF000U + 9999U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);

    in.now_ms = 0xFFFFF000U + 10000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.request_deep_sleep);
    TEST_ASSERT_EQUAL(POWER_GUARD_SHUTDOWN_LOW_BATTERY, out.shutdown_reason);

    /* Carregando ou em OTA suprime corte por bateria baixa */
    power_guard_init(&st);
    in.battery_voltage_v = 3.25f;
    in.battery_charging = true;
    in.now_ms = 1000U;
    power_guard_step(&st, &in, &out);
    in.now_ms = 21000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);
    TEST_ASSERT_FALSE(out.low_bat_warn);

    power_guard_init(&st);
    in.battery_charging = false;
    in.ota_busy = true;
    in.now_ms = 1000U;
    power_guard_step(&st, &in, &out);
    in.now_ms = 21000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);
    TEST_ASSERT_TRUE(out.low_bat_warn);

    /* Protecao termica com histerese (65 C / 60 C) e cap combinado min(40, 50) */
    power_guard_init(&st);
    in.ota_busy = false;
    in.battery_voltage_v = 3.80f;
    in.chip_temp_c = 65.0f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.thermal_warn);
    TEST_ASSERT_EQUAL_UINT8(50U, out.max_brightness_pct);

    in.chip_temp_c = 60.1f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.thermal_warn);

    in.battery_voltage_v = 3.44f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.low_bat_warn);
    TEST_ASSERT_TRUE(out.thermal_warn);
    TEST_ASSERT_EQUAL_UINT8(40U, out.max_brightness_pct);

    in.battery_voltage_v = 3.80f;
    in.chip_temp_c = 60.0f;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.thermal_warn);
    TEST_ASSERT_EQUAL_UINT8(100U, out.max_brightness_pct);

    /* Corte termico >= 75 C por 10 s atua mesmo carregando (LiPo 2 fios sem NTC) */
    power_guard_init(&st);
    in.battery_charging = true;
    in.chip_temp_c = 75.0f;
    in.now_ms = 1000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);
    in.now_ms = 11000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_TRUE(out.request_deep_sleep);
    TEST_ASSERT_EQUAL(POWER_GUARD_SHUTDOWN_OVER_TEMP, out.shutdown_reason);

    /* OTA ativo suprime corte termico temporariamente */
    power_guard_init(&st);
    in.ota_busy = true;
    in.now_ms = 1000U;
    power_guard_step(&st, &in, &out);
    in.now_ms = 21000U;
    power_guard_step(&st, &in, &out);
    TEST_ASSERT_FALSE(out.request_deep_sleep);
}

TEST_CASE("power_telemetry calcula consumo por componente, sleep, slope e CSV", "[core]")
{
    power_telemetry_t st;
    power_telemetry_profile_t c6 = power_telemetry_get_profile(POWER_TELEMETRY_BOARD_C6);
    power_telemetry_profile_t s3 = power_telemetry_get_profile(POWER_TELEMETRY_BOARD_S3);
    TEST_ASSERT_TRUE(s3.cpu_active_ma > c6.cpu_active_ma);

    /* Wraparound uint32_t no accumulate */
    uint32_t t0 = 0xFFFFF000U;
    power_telemetry_init(&st, POWER_TELEMETRY_BOARD_C6, t0);
    power_telemetry_sample_t s = {
        .now_ms = t0 + 30000U,
        .panel_on = true,
        .brightness_pct = 80U,
        .wifi_sta_active = true,
        .wifi_ap_active = false,
        .ble_active = false,
        .imu_active = true,
        .sd_flush_ms_total = 100U,
    };
    power_telemetry_accumulate(&st, &s);

    power_telemetry_env_t env = {
        .epoch_sec = 1798841850U,
        .uptime_ms = 30000U,
        .has_battery = true,
        .vbat_v = 4.00f,
        .charging = false,
        .has_temp = true,
        .temp_c = 34.5f,
        .brightness_pct = 80U,
        .panel_on = true,
        .app_id = "app_youtube",
    };
    power_telemetry_report_t rep;
    power_telemetry_snapshot(&st, &env, "periodic", &rep);
    TEST_ASSERT_EQUAL_UINT32(30000U, rep.active_ms);
    TEST_ASSERT_EQUAL_UINT32(0U, rep.sleep_ms);
    TEST_ASSERT_EQUAL_UINT16(4000U, rep.vbat_mv);
    TEST_ASSERT_EQUAL_UINT8(80U, rep.bright_pct);
    TEST_ASSERT_EQUAL_UINT32(100U, rep.sd_ms);
    TEST_ASSERT_FALSE(rep.has_mv_per_h); /* Ainda na ancora inicial */
    TEST_ASSERT_TRUE(rep.ma_wifi > rep.ma_cpu);
    TEST_ASSERT_EQUAL_STRING("wifi", rep.top_consumer);
    TEST_ASSERT_TRUE(rep.mah_cum > 0.5f);

    /* Segunda janela com 60s de Light Sleep: calcula mV/h real e top=sleep */
    power_telemetry_record_light_sleep(&st, 60000U, t0 + 30000U);
    env.uptime_ms = 30000U;
    env.vbat_v = 3.94f; /* -60 mV em 60 s -> -3600 mV/h */
    env.panel_on = false;
    env.brightness_pct = 0U;
    env.app_id = "none";
    power_telemetry_snapshot(&st, &env, "sleep_wake", &rep);
    TEST_ASSERT_EQUAL_UINT32(60000U, rep.sleep_ms);
    TEST_ASSERT_EQUAL_UINT32(1U, rep.wakes);
    TEST_ASSERT_TRUE(rep.has_mv_per_h);
    TEST_ASSERT_FLOAT_WITHIN(50.0f, -3600.0f, rep.mv_per_h);
    TEST_ASSERT_EQUAL_STRING("sleep", rep.top_consumer);

    /* Entrar em carga reseta ancora e suprime mV/h */
    env.charging = true;
    env.vbat_v = 4.25f;
    power_telemetry_snapshot(&st, &env, "chg_change", &rep);
    TEST_ASSERT_FALSE(rep.has_mv_per_h);

    /* Validacao de header, linha CSV e linha Power: */
    char hdr[256];
    char row[320];
    char logline[256];
    TEST_ASSERT_TRUE(power_telemetry_csv_header(hdr, sizeof(hdr)) > 0U);
    TEST_ASSERT_NOT_NULL(strstr(hdr, "vbat_mv,soc_pct,chg"));
    TEST_ASSERT_NOT_NULL(strstr(hdr, "ma_total,ma_cpu,ma_lcd,ma_wifi"));
    TEST_ASSERT_TRUE(power_telemetry_format_csv_row(&rep, row, sizeof(row)) > 0U);
    TEST_ASSERT_NOT_NULL(strstr(row, "chg_change,4250,100,1"));
    TEST_ASSERT_TRUE(power_telemetry_format_log_line(&rep, logline, sizeof(logline)) > 0U);
    TEST_ASSERT_NOT_NULL(strstr(logline, "ev=chg_change"));
    TEST_ASSERT_NOT_NULL(strstr(logline, "vbat=4250mV"));
}
