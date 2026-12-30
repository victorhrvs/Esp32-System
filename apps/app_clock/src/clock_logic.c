#include "clock_logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CLOCK_PI 3.14159265358979323846f

static uint32_t clamp_u32(uint32_t val, uint32_t lo, uint32_t hi)
{
    if (val < lo) return lo;
    if (val > hi) return hi;
    return val;
}

void clock_prefs_init_defaults(clock_prefs_t *prefs)
{
    if (prefs == NULL) {
        return;
    }
    memset(prefs, 0, sizeof(*prefs));
    prefs->version = CLOCK_PREFS_VERSION;
    prefs->face_style = (uint8_t)CLOCK_FACE_DIGITAL;
    prefs->use_24h = true;
    prefs->show_seconds = true;
    prefs->keep_screen_on = true;
    prefs->theme = (uint8_t)CLOCK_THEME_CYAN;
}

void clock_prefs_sanitize(clock_prefs_t *prefs)
{
    if (prefs == NULL) {
        return;
    }
    if (prefs->version != CLOCK_PREFS_VERSION) {
        clock_prefs_init_defaults(prefs);
        return;
    }
    if (prefs->face_style > (uint8_t)CLOCK_FACE_ANALOG) {
        prefs->face_style = (uint8_t)CLOCK_FACE_DIGITAL;
    }
    if (prefs->theme >= (uint8_t)CLOCK_THEME_COUNT) {
        prefs->theme = (uint8_t)CLOCK_THEME_CYAN;
    }
}

uint32_t clock_theme_accent_hex(clock_theme_t theme)
{
    switch (theme) {
        case CLOCK_THEME_AMBER: return 0xF59E0B;
        case CLOCK_THEME_GREEN: return 0x22C55E;
        case CLOCK_THEME_WHITE: return 0xF8FAFC;
        case CLOCK_THEME_CYAN:
        default:                return 0x38BDF8;
    }
}

const char *clock_theme_name(clock_theme_t theme)
{
    switch (theme) {
        case CLOCK_THEME_AMBER: return "Âmbar";
        case CLOCK_THEME_GREEN: return "Verde";
        case CLOCK_THEME_WHITE: return "Branco";
        case CLOCK_THEME_CYAN:
        default:                return "Ciano";
    }
}

void clock_format_time(const struct tm *t,
                       bool use_24h,
                       bool show_seconds,
                       char *hm_buf,
                       size_t hm_sz,
                       char *sec_buf,
                       size_t sec_sz,
                       char *ampm_buf,
                       size_t ampm_sz)
{
    if (t == NULL) {
        if (hm_buf && hm_sz > 0) snprintf(hm_buf, hm_sz, "--:--");
        if (sec_buf && sec_sz > 0) sec_buf[0] = '\0';
        if (ampm_buf && ampm_sz > 0) ampm_buf[0] = '\0';
        return;
    }

    int hr = t->tm_hour;
    int mn = t->tm_min;
    int sc = t->tm_sec;
    if (hr < 0 || hr > 23) hr = 0;
    if (mn < 0 || mn > 59) mn = 0;
    if (sc < 0 || sc > 59) sc = 0;

    if (use_24h) {
        if (hm_buf && hm_sz > 0) {
            snprintf(hm_buf, hm_sz, "%02d:%02d", hr, mn);
        }
        if (ampm_buf && ampm_sz > 0) {
            ampm_buf[0] = '\0';
        }
    } else {
        bool is_pm = (hr >= 12);
        int h12 = hr % 12;
        if (h12 == 0) h12 = 12;
        if (hm_buf && hm_sz > 0) {
            snprintf(hm_buf, hm_sz, "%02d:%02d", h12, mn);
        }
        if (ampm_buf && ampm_sz > 0) {
            snprintf(ampm_buf, ampm_sz, "%s", is_pm ? "PM" : "AM");
        }
    }

    if (sec_buf && sec_sz > 0) {
        if (show_seconds) {
            snprintf(sec_buf, sec_sz, ":%02d", sc);
        } else {
            sec_buf[0] = '\0';
        }
    }
}

void clock_format_date_ptbr(const struct tm *t, char *buf, size_t sz)
{
    static const char *const k_wday[7] = {
        "Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sáb"
    };
    static const char *const k_mon[12] = {
        "Jan", "Fev", "Mar", "Abr", "Mai", "Jun",
        "Jul", "Ago", "Set", "Out", "Nov", "Dez"
    };

    if (buf == NULL || sz == 0) {
        return;
    }
    if (t == NULL) {
        snprintf(buf, sz, "--, -- --- ----");
        return;
    }
    int wd = (t->tm_wday >= 0 && t->tm_wday < 7) ? t->tm_wday : 0;
    int mo = (t->tm_mon >= 0 && t->tm_mon < 12) ? t->tm_mon : 0;
    int day = (t->tm_mday >= 1 && t->tm_mday <= 31) ? t->tm_mday : 1;
    int year = t->tm_year + 1900;
    snprintf(buf, sz, "%s, %02d %s %04d", k_wday[wd], day, k_mon[mo], year);
}

void clock_calc_hand_endpoint(int cx, int cy, int length, float angle_deg, int *out_x, int *out_y)
{
    float rad = (angle_deg - 90.0f) * (CLOCK_PI / 180.0f);
    int x = cx + (int)lroundf((float)length * cosf(rad));
    int y = cy + (int)lroundf((float)length * sinf(rad));
    if (out_x != NULL) *out_x = x;
    if (out_y != NULL) *out_y = y;
}

void clock_calc_hands(int hour,
                      int min,
                      int sec,
                      int cx,
                      int cy,
                      int r_h,
                      int r_m,
                      int r_s,
                      clock_hands_pts_t *out)
{
    if (out == NULL) {
        return;
    }
    int h = ((hour % 12) + 12) % 12;
    int m = ((min % 60) + 60) % 60;
    int s = ((sec % 60) + 60) % 60;

    float h_deg = (float)h * 30.0f + (float)m * 0.5f;
    float m_deg = (float)m * 6.0f + (float)s * 0.1f;
    float s_deg = (float)s * 6.0f;

    clock_calc_hand_endpoint(cx, cy, r_h, h_deg, &out->hx, &out->hy);
    clock_calc_hand_endpoint(cx, cy, r_m, m_deg, &out->mx, &out->my);
    clock_calc_hand_endpoint(cx, cy, r_s, s_deg, &out->sx, &out->sy);
}

void clock_sw_reset(clock_stopwatch_t *sw)
{
    if (sw == NULL) {
        return;
    }
    memset(sw, 0, sizeof(*sw));
}

void clock_sw_toggle(clock_stopwatch_t *sw)
{
    if (sw == NULL) {
        return;
    }
    sw->running = !sw->running;
}

void clock_sw_tick(clock_stopwatch_t *sw, uint32_t dt_ms)
{
    if (sw == NULL || !sw->running) {
        return;
    }
    const uint32_t max_ms = 359999999U; /* 99:59:59.999 */
    if (dt_ms >= max_ms - sw->elapsed_ms) {
        sw->elapsed_ms = max_ms;
    } else {
        sw->elapsed_ms += dt_ms;
    }
}

bool clock_sw_lap(clock_stopwatch_t *sw)
{
    if (sw == NULL || sw->elapsed_ms == 0U) {
        return false;
    }
    sw->total_laps++;
    for (int i = CLOCK_MAX_LAPS - 1; i > 0; i--) {
        sw->laps_ms[i] = sw->laps_ms[i - 1];
        sw->lap_nums[i] = sw->lap_nums[i - 1];
    }
    sw->laps_ms[0] = sw->elapsed_ms;
    sw->lap_nums[0] = sw->total_laps;
    if (sw->lap_count < CLOCK_MAX_LAPS) {
        sw->lap_count++;
    }
    return true;
}

void clock_sw_format(uint32_t ms, char *buf, size_t sz)
{
    if (buf == NULL || sz == 0) {
        return;
    }
    uint32_t total_sec = ms / 1000U;
    uint32_t tenths = (ms % 1000U) / 100U;
    uint32_t sec = total_sec % 60U;
    uint32_t min = (total_sec / 60U) % 60U;
    uint32_t hrs = total_sec / 3600U;

    if (hrs > 0U) {
        if (hrs > 99U) hrs = 99U;
        snprintf(buf, sz, "%lu:%02lu:%02lu",
                 (unsigned long)hrs, (unsigned long)min, (unsigned long)sec);
    } else {
        snprintf(buf, sz, "%02lu:%02lu.%lu",
                 (unsigned long)min, (unsigned long)sec, (unsigned long)tenths);
    }
}

void clock_tmr_init(clock_timer_t *tmr, uint32_t duration_sec)
{
    if (tmr == NULL) {
        return;
    }
    memset(tmr, 0, sizeof(*tmr));
    uint32_t sec = clamp_u32(duration_sec, CLOCK_TIMER_MIN_SEC, CLOCK_TIMER_MAX_SEC);
    tmr->duration_ms = sec * 1000U;
    tmr->remaining_ms = tmr->duration_ms;
}

void clock_tmr_set_duration_sec(clock_timer_t *tmr, uint32_t duration_sec)
{
    if (tmr == NULL) {
        return;
    }
    uint32_t sec = clamp_u32(duration_sec, CLOCK_TIMER_MIN_SEC, CLOCK_TIMER_MAX_SEC);
    tmr->running = false;
    tmr->finished = false;
    tmr->flash_phase = false;
    tmr->flash_accum_ms = 0U;
    tmr->duration_ms = sec * 1000U;
    tmr->remaining_ms = tmr->duration_ms;
}

void clock_tmr_adjust_sec(clock_timer_t *tmr, int32_t delta_sec)
{
    if (tmr == NULL) {
        return;
    }
    int64_t cur_sec = (int64_t)(tmr->duration_ms / 1000U);
    int64_t next_sec = cur_sec + (int64_t)delta_sec;
    if (next_sec < (int64_t)CLOCK_TIMER_MIN_SEC) {
        next_sec = (int64_t)CLOCK_TIMER_MIN_SEC;
    } else if (next_sec > (int64_t)CLOCK_TIMER_MAX_SEC) {
        next_sec = (int64_t)CLOCK_TIMER_MAX_SEC;
    }
    clock_tmr_set_duration_sec(tmr, (uint32_t)next_sec);
}

void clock_tmr_toggle(clock_timer_t *tmr)
{
    if (tmr == NULL) {
        return;
    }
    if (tmr->finished) {
        clock_tmr_dismiss_alarm(tmr);
        return;
    }
    if (tmr->remaining_ms == 0U) {
        tmr->remaining_ms = tmr->duration_ms;
    }
    tmr->running = !tmr->running;
}

void clock_tmr_reset(clock_timer_t *tmr)
{
    if (tmr == NULL) {
        return;
    }
    tmr->running = false;
    tmr->finished = false;
    tmr->flash_phase = false;
    tmr->flash_accum_ms = 0U;
    tmr->remaining_ms = tmr->duration_ms;
}

void clock_tmr_dismiss_alarm(clock_timer_t *tmr)
{
    clock_tmr_reset(tmr);
}

bool clock_tmr_tick(clock_timer_t *tmr, uint32_t dt_ms)
{
    if (tmr == NULL) {
        return false;
    }
    if (tmr->finished) {
        tmr->flash_accum_ms += dt_ms;
        if (tmr->flash_accum_ms >= CLOCK_TIMER_FLASH_MS) {
            tmr->flash_accum_ms %= CLOCK_TIMER_FLASH_MS;
            tmr->flash_phase = !tmr->flash_phase;
        }
        return false;
    }
    if (!tmr->running) {
        return false;
    }
    if (dt_ms >= tmr->remaining_ms) {
        tmr->remaining_ms = 0U;
        tmr->running = false;
        tmr->finished = true;
        tmr->flash_phase = true;
        tmr->flash_accum_ms = 0U;
        return true;
    }
    tmr->remaining_ms -= dt_ms;
    return false;
}

uint8_t clock_tmr_progress_pct(const clock_timer_t *tmr)
{
    if (tmr == NULL || tmr->duration_ms == 0U) {
        return 0U;
    }
    if (tmr->remaining_ms >= tmr->duration_ms) {
        return 100U;
    }
    uint32_t pct = (uint32_t)(((uint64_t)tmr->remaining_ms * 100U) / (uint64_t)tmr->duration_ms);
    if (pct > 100U) pct = 100U;
    return (uint8_t)pct;
}

void clock_tmr_format(uint32_t ms, char *buf, size_t sz)
{
    if (buf == NULL || sz == 0) {
        return;
    }
    /* Round up partial seconds while > 0 so countdown visibly hits 00:00 at true finish */
    uint32_t total_sec = (ms == 0U) ? 0U : ((ms + 999U) / 1000U);
    uint32_t min = total_sec / 60U;
    uint32_t sec = total_sec % 60U;
    if (min > 99U) min = 99U;
    snprintf(buf, sz, "%02lu:%02lu", (unsigned long)min, (unsigned long)sec);
}

int64_t clock_adjust_epoch_hm(int64_t current_epoch, int delta_hours, int delta_minutes)
{
    int64_t base = (current_epoch < CLOCK_MIN_VALID_EPOCH) ? CLOCK_MIN_VALID_EPOCH : current_epoch;
    int64_t delta = (int64_t)delta_hours * 3600LL + (int64_t)delta_minutes * 60LL;
    int64_t next = base + delta;
    if (next < CLOCK_MIN_VALID_EPOCH) {
        next = CLOCK_MIN_VALID_EPOCH;
    }
    return next;
}
