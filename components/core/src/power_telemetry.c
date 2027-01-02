#include "power_telemetry.h"
#include "storage_service.h"
#include "ui_status_bar.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define POWER_TEL_MAX_STEP_MS       60000U
#define POWER_TEL_MIN_SLOPE_ELAP_S  60U

power_telemetry_profile_t power_telemetry_get_profile(power_telemetry_board_t board)
{
    if (board == POWER_TELEMETRY_BOARD_C6) {
        power_telemetry_profile_t p = {
            .cpu_active_ma    = 28.0f,
            .light_sleep_ma   = 1.8f,
            .lcd_ctrl_ma      = 8.0f,
            .backlight_100_ma = 38.0f,
            .wifi_sta_ma      = 42.0f,
            .wifi_ap_ma       = 85.0f,
            .ble_ma           = 18.0f,
            .imu_ma           = 0.6f,
            .sd_write_ma      = 35.0f,
        };
        return p;
    }

    power_telemetry_profile_t p = {
        .cpu_active_ma    = 55.0f,
        .light_sleep_ma   = 3.0f,
        .lcd_ctrl_ma      = 8.0f,
        .backlight_100_ma = 38.0f,
        .wifi_sta_ma      = 52.0f,
        .wifi_ap_ma       = 98.0f,
        .ble_ma           = 22.0f,
        .imu_ma           = 0.6f,
        .sd_write_ma      = 40.0f,
    };
    return p;
}

static void reset_window(power_telemetry_t *st)
{
    st->win_active_ms = 0U;
    st->win_sleep_ms = 0U;
    st->win_wakes = 0U;
    st->win_lcd_on_ms = 0U;
    st->win_bright_ms_sum = 0ULL;
    st->win_wifi_sta_ms = 0U;
    st->win_wifi_ap_ms = 0U;
    st->win_ble_ms = 0U;
    st->win_imu_ms = 0U;
    st->win_sd_ms = 0U;
}

void power_telemetry_init(power_telemetry_t *st,
                          power_telemetry_board_t board,
                          uint32_t now_ms)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->profile = power_telemetry_get_profile(board);
    st->inited = true;
    st->last_tick_ms = now_ms;
}

void power_telemetry_accumulate(power_telemetry_t *st,
                                const power_telemetry_sample_t *s)
{
    if (st == NULL || s == NULL || !st->inited) {
        return;
    }
    int32_t delta = (int32_t)(s->now_ms - st->last_tick_ms);
    if (delta <= 0) {
        return;
    }
    uint32_t dt = (uint32_t)delta;
    if (dt > POWER_TEL_MAX_STEP_MS) {
        dt = POWER_TEL_MAX_STEP_MS;
    }
    st->last_tick_ms = s->now_ms;

    st->win_active_ms += dt;
    if (s->panel_on) {
        st->win_lcd_on_ms += dt;
    }
    uint32_t br = (s->brightness_pct > 100U) ? 100U : (uint32_t)s->brightness_pct;
    st->win_bright_ms_sum += (uint64_t)br * (uint64_t)dt;
    if (s->wifi_ap_active) {
        st->win_wifi_ap_ms += dt;
    } else if (s->wifi_sta_active) {
        st->win_wifi_sta_ms += dt;
    }
    if (s->ble_active) {
        st->win_ble_ms += dt;
    }
    if (s->imu_active) {
        st->win_imu_ms += dt;
    }

    int32_t sd_delta = (int32_t)(s->sd_flush_ms_total - st->last_sd_flush_ms);
    st->last_sd_flush_ms = s->sd_flush_ms_total;
    if (sd_delta > 0) {
        uint32_t sd_dt = (uint32_t)sd_delta;
        if (sd_dt > dt) {
            sd_dt = dt;
        }
        st->win_sd_ms += sd_dt;
    }
}

void power_telemetry_record_light_sleep(power_telemetry_t *st,
                                        uint32_t sleep_ms,
                                        uint32_t wake_now_ms)
{
    if (st == NULL || !st->inited) {
        return;
    }
    st->win_sleep_ms += sleep_ms;
    st->cum_sleep_ms += sleep_ms;
    st->win_wakes++;
    st->last_tick_ms = wake_now_ms;
}

static void pick_top_consumer(const power_telemetry_report_t *rep,
                              char *out,
                              size_t out_sz)
{
    if (rep->sleep_ms > rep->active_ms && rep->ma_total < 5.0f) {
        snprintf(out, out_sz, "sleep");
        return;
    }
    const char *best_name = "cpu";
    float best_ma = rep->ma_cpu;
    if (rep->ma_lcd > best_ma) {
        best_ma = rep->ma_lcd;
        best_name = "lcd";
    }
    if (rep->ma_wifi > best_ma) {
        best_ma = rep->ma_wifi;
        best_name = "wifi";
    }
    if (rep->ma_ble > best_ma) {
        best_ma = rep->ma_ble;
        best_name = "ble";
    }
    if (rep->ma_sd > best_ma) {
        best_ma = rep->ma_sd;
        best_name = "sd";
    }
    if (rep->ma_imu > best_ma) {
        best_name = "imu";
    }
    snprintf(out, out_sz, "%s", best_name);
}

void power_telemetry_snapshot(power_telemetry_t *st,
                              const power_telemetry_env_t *env,
                              const char *event_name,
                              power_telemetry_report_t *out)
{
    if (st == NULL || env == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->epoch_sec = env->epoch_sec;
    out->uptime_s = env->uptime_ms / 1000U;
    snprintf(out->event, sizeof(out->event), "%s",
             (event_name != NULL && event_name[0] != '\0') ? event_name : "periodic");
    snprintf(out->app_id, sizeof(out->app_id), "%s",
             (env->app_id != NULL && env->app_id[0] != '\0') ? env->app_id : "none");

    out->has_battery = env->has_battery;
    out->charging = env->charging;
    if (env->has_battery && env->vbat_v > 0.0f) {
        float mv = env->vbat_v * 1000.0f;
        if (mv > 65535.0f) {
            mv = 65535.0f;
        }
        out->vbat_mv = (uint16_t)(mv + 0.5f);
        out->soc_pct = ui_status_bar_voltage_to_pct(env->vbat_v);
    } else {
        out->vbat_mv = 0U;
        out->soc_pct = 0;
    }

    out->has_temp = env->has_temp;
    out->temp_c = env->temp_c;

    /* Slope real de descarga em mV/h (apenas fora de carga e com >= 60 s decorridos) */
    uint32_t elapsed_s = out->uptime_s + (st->cum_sleep_ms / 1000U);
    if (!env->has_battery || out->vbat_mv < 2000U || env->charging) {
        st->anchor_valid = false;
        st->anchor_charging = env->charging;
    } else if (!st->anchor_valid || st->anchor_charging != env->charging) {
        st->anchor_valid = true;
        st->anchor_charging = env->charging;
        st->anchor_vbat_mv = out->vbat_mv;
        st->anchor_elapsed_s = elapsed_s;
    } else if (elapsed_s > st->anchor_elapsed_s) {
        uint32_t dt_s = elapsed_s - st->anchor_elapsed_s;
        if (dt_s >= POWER_TEL_MIN_SLOPE_ELAP_S) {
            float dv_mv = (float)((int32_t)out->vbat_mv - (int32_t)st->anchor_vbat_mv);
            out->has_mv_per_h = true;
            out->mv_per_h = (dv_mv * 3600.0f) / (float)dt_s;
        }
    }

    uint32_t win_ms = st->win_active_ms + st->win_sleep_ms;
    out->win_ms = win_ms;
    out->active_ms = st->win_active_ms;
    out->sleep_ms = st->win_sleep_ms;
    out->wakes = st->win_wakes;
    out->lcd_ms = st->win_lcd_on_ms;
    out->wifi_ms = st->win_wifi_sta_ms + st->win_wifi_ap_ms;
    out->ble_ms = st->win_ble_ms;
    out->imu_ms = st->win_imu_ms;
    out->sd_ms = st->win_sd_ms;

    if (win_ms > 0U) {
        float denom = (float)win_ms;
        if (st->win_active_ms > 0U) {
            uint64_t avg_br = st->win_bright_ms_sum / (uint64_t)st->win_active_ms;
            out->bright_pct = (uint8_t)((avg_br > 100ULL) ? 100U : avg_br);
        } else {
            out->bright_pct = 0U;
        }
        out->ma_cpu = (st->profile.cpu_active_ma * (float)st->win_active_ms +
                       st->profile.light_sleep_ma * (float)st->win_sleep_ms) / denom;
        out->ma_lcd = (st->profile.lcd_ctrl_ma * (float)st->win_lcd_on_ms +
                       st->profile.backlight_100_ma * ((float)st->win_bright_ms_sum / 100.0f)) / denom;
        out->ma_wifi = (st->profile.wifi_sta_ma * (float)st->win_wifi_sta_ms +
                        st->profile.wifi_ap_ma * (float)st->win_wifi_ap_ms) / denom;
        out->ma_ble = (st->profile.ble_ma * (float)st->win_ble_ms) / denom;
        out->ma_imu = (st->profile.imu_ma * (float)st->win_imu_ms) / denom;
        out->ma_sd = (st->profile.sd_write_ma * (float)st->win_sd_ms) / denom;
        out->ma_total = out->ma_cpu + out->ma_lcd + out->ma_wifi +
                        out->ma_ble + out->ma_imu + out->ma_sd;
        st->cum_mah += out->ma_total * (denom / 3600000.0f);
    } else {
        uint8_t br = (env->brightness_pct > 100U) ? 100U : env->brightness_pct;
        out->bright_pct = env->panel_on ? br : 0U;
        out->ma_cpu = st->profile.cpu_active_ma;
        out->ma_lcd = env->panel_on
                          ? (st->profile.lcd_ctrl_ma + st->profile.backlight_100_ma * ((float)br / 100.0f))
                          : 0.0f;
        out->ma_total = out->ma_cpu + out->ma_lcd;
    }

    out->mah_cum = st->cum_mah;
    pick_top_consumer(out, out->top_consumer, sizeof(out->top_consumer));
    reset_window(st);
}

static void format_hhmmss(uint32_t epoch_sec, char *out, size_t out_sz)
{
    if (epoch_sec < STORAGE_SERVICE_MIN_VALID_EPOCH) {
        snprintf(out, out_sz, "--:--:--");
        return;
    }
    time_t t = (time_t)epoch_sec;
    struct tm tm_val;
    memset(&tm_val, 0, sizeof(tm_val));
#if defined(_WIN32)
    if (localtime_s(&tm_val, &t) == 0) {
        snprintf(out, out_sz, "%02d:%02d:%02d",
                 tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    } else {
        snprintf(out, out_sz, "--:--:--");
    }
#else
    if (localtime_r(&t, &tm_val) != NULL) {
        snprintf(out, out_sz, "%02d:%02d:%02d",
                 tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    } else {
        snprintf(out, out_sz, "--:--:--");
    }
#endif
}

size_t power_telemetry_csv_header(char *out, size_t out_sz)
{
    if (out == NULL || out_sz == 0U) {
        return 0U;
    }
    int n = snprintf(
        out, out_sz,
        "epoch,time,uptime_s,event,vbat_mv,soc_pct,chg,temp_c,mv_per_h,"
        "win_s,active_ms,sleep_ms,wakes,bright_pct,lcd_ms,wifi_ms,ble_ms,"
        "imu_ms,sd_ms,ma_total,ma_cpu,ma_lcd,ma_wifi,ma_ble,ma_imu,ma_sd,"
        "mah_cum,top,app");
    if (n <= 0) {
        out[0] = '\0';
        return 0U;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1U) : (size_t)n;
}

size_t power_telemetry_format_csv_row(const power_telemetry_report_t *rep,
                                      char *out,
                                      size_t out_sz)
{
    if (rep == NULL || out == NULL || out_sz == 0U) {
        return 0U;
    }
    char time_buf[12];
    format_hhmmss(rep->epoch_sec, time_buf, sizeof(time_buf));
    char temp_buf[12];
    if (rep->has_temp) {
        snprintf(temp_buf, sizeof(temp_buf), "%.1f", (double)rep->temp_c);
    } else {
        temp_buf[0] = '\0';
    }
    char slope_buf[16];
    if (rep->has_mv_per_h) {
        snprintf(slope_buf, sizeof(slope_buf), "%.1f", (double)rep->mv_per_h);
    } else {
        slope_buf[0] = '\0';
    }
    float win_s = (float)rep->win_ms / 1000.0f;
    int n = snprintf(
        out, out_sz,
        "%lu,%s,%lu,%s,%u,%d,%d,%s,%s,%.1f,%lu,%lu,%lu,%u,%lu,%lu,%lu,%lu,%lu,"
        "%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%s,%s",
        (unsigned long)rep->epoch_sec,
        time_buf,
        (unsigned long)rep->uptime_s,
        rep->event,
        (unsigned)rep->vbat_mv,
        rep->soc_pct,
        rep->charging ? 1 : 0,
        temp_buf,
        slope_buf,
        (double)win_s,
        (unsigned long)rep->active_ms,
        (unsigned long)rep->sleep_ms,
        (unsigned long)rep->wakes,
        (unsigned)rep->bright_pct,
        (unsigned long)rep->lcd_ms,
        (unsigned long)rep->wifi_ms,
        (unsigned long)rep->ble_ms,
        (unsigned long)rep->imu_ms,
        (unsigned long)rep->sd_ms,
        (double)rep->ma_total,
        (double)rep->ma_cpu,
        (double)rep->ma_lcd,
        (double)rep->ma_wifi,
        (double)rep->ma_ble,
        (double)rep->ma_imu,
        (double)rep->ma_sd,
        (double)rep->mah_cum,
        rep->top_consumer,
        rep->app_id);
    if (n <= 0) {
        out[0] = '\0';
        return 0U;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1U) : (size_t)n;
}

size_t power_telemetry_format_log_line(const power_telemetry_report_t *rep,
                                       char *out,
                                       size_t out_sz)
{
    if (rep == NULL || out == NULL || out_sz == 0U) {
        return 0U;
    }
    char slope_buf[24];
    if (rep->has_mv_per_h) {
        snprintf(slope_buf, sizeof(slope_buf), " %.0fmV/h", (double)rep->mv_per_h);
    } else {
        slope_buf[0] = '\0';
    }
    float temp_disp = rep->has_temp ? rep->temp_c : 0.0f;
    float slp_pct = (rep->win_ms > 0U)
                        ? (100.0f * (float)rep->sleep_ms / (float)rep->win_ms)
                        : 0.0f;
    int n = snprintf(
        out, out_sz,
        "ev=%s vbat=%umV(%d%%) chg=%d temp=%.1fC%s | est=%.1fmA(cum=%.2fmAh) top=%s "
        "[cpu=%.1f lcd=%.1f@%u%% wifi=%.1f ble=%.1f imu=%.1f sd=%.1f] slp=%.0f%% wakes=%lu app=%s",
        rep->event,
        (unsigned)rep->vbat_mv,
        rep->soc_pct,
        rep->charging ? 1 : 0,
        (double)temp_disp,
        slope_buf,
        (double)rep->ma_total,
        (double)rep->mah_cum,
        rep->top_consumer,
        (double)rep->ma_cpu,
        (double)rep->ma_lcd,
        (unsigned)rep->bright_pct,
        (double)rep->ma_wifi,
        (double)rep->ma_ble,
        (double)rep->ma_imu,
        (double)rep->ma_sd,
        (double)slp_pct,
        (unsigned long)rep->wakes,
        rep->app_id);
    if (n <= 0) {
        out[0] = '\0';
        return 0U;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1U) : (size_t)n;
}
