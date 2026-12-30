#ifndef CLOCK_LOGIC_H
#define CLOCK_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CLOCK_PREFS_VERSION     1U
#define CLOCK_MAX_LAPS          3
#define CLOCK_TIMER_MIN_SEC     10U
#define CLOCK_TIMER_MAX_SEC     5999U /* 99:59 */
#define CLOCK_TIMER_DEFAULT_SEC 300U  /* 05:00 */
#define CLOCK_TIMER_FLASH_MS    500U
#define CLOCK_MIN_VALID_EPOCH   1767225600LL /* 2026-01-01 00:00:00 UTC */

typedef enum {
    CLOCK_FACE_DIGITAL = 0,
    CLOCK_FACE_ANALOG  = 1,
} clock_face_style_t;

typedef enum {
    CLOCK_THEME_CYAN  = 0,
    CLOCK_THEME_AMBER = 1,
    CLOCK_THEME_GREEN = 2,
    CLOCK_THEME_WHITE = 3,
    CLOCK_THEME_COUNT = 4,
} clock_theme_t;

typedef struct {
    uint8_t version;
    uint8_t face_style;
    bool use_24h;
    bool show_seconds;
    bool keep_screen_on;
    uint8_t theme;
} clock_prefs_t;

typedef struct {
    int hx;
    int hy;
    int mx;
    int my;
    int sx;
    int sy;
} clock_hands_pts_t;

typedef struct {
    bool running;
    uint32_t elapsed_ms;
    uint32_t total_laps;
    uint8_t lap_count;
    uint32_t laps_ms[CLOCK_MAX_LAPS];
    uint32_t lap_nums[CLOCK_MAX_LAPS];
} clock_stopwatch_t;

typedef struct {
    bool running;
    bool finished;
    bool flash_phase;
    uint32_t duration_ms;
    uint32_t remaining_ms;
    uint32_t flash_accum_ms;
} clock_timer_t;

void clock_prefs_init_defaults(clock_prefs_t *prefs);
void clock_prefs_sanitize(clock_prefs_t *prefs);
uint32_t clock_theme_accent_hex(clock_theme_t theme);
const char *clock_theme_name(clock_theme_t theme);

void clock_format_time(const struct tm *t,
                       bool use_24h,
                       bool show_seconds,
                       char *hm_buf,
                       size_t hm_sz,
                       char *sec_buf,
                       size_t sec_sz,
                       char *ampm_buf,
                       size_t ampm_sz);
void clock_format_date_ptbr(const struct tm *t, char *buf, size_t sz);

void clock_calc_hand_endpoint(int cx, int cy, int length, float angle_deg, int *out_x, int *out_y);
void clock_calc_hands(int hour,
                      int min,
                      int sec,
                      int cx,
                      int cy,
                      int r_h,
                      int r_m,
                      int r_s,
                      clock_hands_pts_t *out);

void clock_sw_reset(clock_stopwatch_t *sw);
void clock_sw_toggle(clock_stopwatch_t *sw);
void clock_sw_tick(clock_stopwatch_t *sw, uint32_t dt_ms);
bool clock_sw_lap(clock_stopwatch_t *sw);
void clock_sw_format(uint32_t ms, char *buf, size_t sz);

void clock_tmr_init(clock_timer_t *tmr, uint32_t duration_sec);
void clock_tmr_set_duration_sec(clock_timer_t *tmr, uint32_t duration_sec);
void clock_tmr_adjust_sec(clock_timer_t *tmr, int32_t delta_sec);
void clock_tmr_toggle(clock_timer_t *tmr);
void clock_tmr_reset(clock_timer_t *tmr);
void clock_tmr_dismiss_alarm(clock_timer_t *tmr);
bool clock_tmr_tick(clock_timer_t *tmr, uint32_t dt_ms);
uint8_t clock_tmr_progress_pct(const clock_timer_t *tmr);
void clock_tmr_format(uint32_t ms, char *buf, size_t sz);

int64_t clock_adjust_epoch_hm(int64_t current_epoch, int delta_hours, int delta_minutes);

#ifdef __cplusplus
}
#endif

#endif /* CLOCK_LOGIC_H */
