#ifndef POWER_TELEMETRY_H
#define POWER_TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    POWER_TELEMETRY_BOARD_S3 = 0,
    POWER_TELEMETRY_BOARD_C6 = 1,
} power_telemetry_board_t;

typedef struct {
    float cpu_active_ma;
    float light_sleep_ma;
    float lcd_ctrl_ma;
    float backlight_100_ma;
    float wifi_sta_ma;
    float wifi_ap_ma;
    float ble_ma;
    float imu_ma;
    float sd_write_ma;
} power_telemetry_profile_t;

typedef struct {
    uint32_t now_ms;
    bool panel_on;
    uint8_t brightness_pct;
    bool wifi_sta_active;
    bool wifi_ap_active;
    bool ble_active;
    bool imu_active;
    uint32_t sd_flush_ms_total;
} power_telemetry_sample_t;

typedef struct {
    uint32_t epoch_sec;
    uint32_t uptime_ms;
    bool has_battery;
    float vbat_v;
    bool charging;
    bool has_temp;
    float temp_c;
    uint8_t brightness_pct;
    bool panel_on;
    const char *app_id;
} power_telemetry_env_t;

typedef struct {
    uint32_t epoch_sec;
    uint32_t uptime_s;
    char event[20];
    uint16_t vbat_mv;
    bool has_battery;
    int soc_pct;
    bool charging;
    bool has_temp;
    float temp_c;
    bool has_mv_per_h;
    float mv_per_h;
    uint32_t win_ms;
    uint32_t active_ms;
    uint32_t sleep_ms;
    uint32_t wakes;
    uint8_t bright_pct;
    uint32_t lcd_ms;
    uint32_t wifi_ms;
    uint32_t ble_ms;
    uint32_t imu_ms;
    uint32_t sd_ms;
    float ma_total;
    float ma_cpu;
    float ma_lcd;
    float ma_wifi;
    float ma_ble;
    float ma_imu;
    float ma_sd;
    float mah_cum;
    char top_consumer[12];
    char app_id[24];
} power_telemetry_report_t;

typedef struct {
    power_telemetry_profile_t profile;
    bool inited;
    uint32_t last_tick_ms;
    uint32_t last_sd_flush_ms;

    uint32_t win_active_ms;
    uint32_t win_sleep_ms;
    uint32_t win_wakes;
    uint32_t win_lcd_on_ms;
    uint64_t win_bright_ms_sum;
    uint32_t win_wifi_sta_ms;
    uint32_t win_wifi_ap_ms;
    uint32_t win_ble_ms;
    uint32_t win_imu_ms;
    uint32_t win_sd_ms;

    uint32_t cum_sleep_ms;
    float cum_mah;

    bool anchor_valid;
    bool anchor_charging;
    uint16_t anchor_vbat_mv;
    uint32_t anchor_elapsed_s;
} power_telemetry_t;

power_telemetry_profile_t power_telemetry_get_profile(power_telemetry_board_t board);
void power_telemetry_init(power_telemetry_t *st,
                          power_telemetry_board_t board,
                          uint32_t now_ms);
void power_telemetry_accumulate(power_telemetry_t *st,
                                const power_telemetry_sample_t *s);
void power_telemetry_record_light_sleep(power_telemetry_t *st,
                                        uint32_t sleep_ms,
                                        uint32_t wake_now_ms);
void power_telemetry_snapshot(power_telemetry_t *st,
                              const power_telemetry_env_t *env,
                              const char *event_name,
                              power_telemetry_report_t *out);
size_t power_telemetry_csv_header(char *out, size_t out_sz);
size_t power_telemetry_format_csv_row(const power_telemetry_report_t *rep,
                                      char *out,
                                      size_t out_sz);
size_t power_telemetry_format_log_line(const power_telemetry_report_t *rep,
                                       char *out,
                                       size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif /* POWER_TELEMETRY_H */
