#include "app_clock.h"
#include "clock_storage.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"
#include "wifi_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "app_clock";

typedef enum {
    CLOCK_SYNC_IDLE = 0,
    CLOCK_SYNC_PENDING,
    CLOCK_SYNC_OK,
    CLOCK_SYNC_SOFTAP_BLOCKED,
    CLOCK_SYNC_FAILED,
} clock_sync_ui_state_t;

typedef struct {
    const app_runtime_api_t *api;
    clock_prefs_t prefs;
    clock_stopwatch_t sw;
    clock_timer_t tmr;
    uint32_t tick_count;
    clock_sync_ui_state_t sync_state;
    uint8_t active_page;
    lv_timer_t *ui_timer;
    uint32_t last_lv_tick_ms;
    int last_hand_sec;

    /* Page 0: Clock */
    lv_obj_t *page0;
    lv_obj_t *p0_sync_pill;
    lv_obj_t *p0_sync_lbl;
    lv_obj_t *p0_face_btn;
    lv_obj_t *p0_dig_box;
    lv_obj_t *p0_lbl_hm;
    lv_obj_t *p0_lbl_sec;
    lv_obj_t *p0_lbl_ampm;
    lv_obj_t *p0_lbl_date;
    lv_obj_t *p0_lbl_hint;
    lv_obj_t *p0_ana_box;
    lv_obj_t *p0_dial;
    lv_obj_t *p0_scale;
    lv_obj_t *p0_hand_h;
    lv_obj_t *p0_hand_m;
    lv_obj_t *p0_hand_s;
    lv_obj_t *p0_pivot;
    lv_obj_t *p0_ana_info_hm;
    lv_obj_t *p0_ana_info_date;
    lv_obj_t *p0_ana_info_hint;
    lv_point_precise_t hour_pts[2];
    lv_point_precise_t min_pts[2];
    lv_point_precise_t sec_pts[2];
    int dial_cx;
    int dial_cy;
    int dial_rh;
    int dial_rm;
    int dial_rs;

    /* Page 1: Stopwatch */
    lv_obj_t *page1;
    lv_obj_t *p1_badge;
    lv_obj_t *p1_lbl_time;
    lv_obj_t *p1_btn_toggle;
    lv_obj_t *p1_lbl_toggle;
    lv_obj_t *p1_btn_lap;
    lv_obj_t *p1_btn_reset;
    lv_obj_t *p1_lbl_laps[CLOCK_MAX_LAPS];

    /* Page 2: Timer */
    lv_obj_t *page2;
    lv_obj_t *p2_card;
    lv_obj_t *p2_badge;
    lv_obj_t *p2_alert_banner;
    lv_obj_t *p2_alert_lbl;
    lv_obj_t *p2_lbl_time;
    lv_obj_t *p2_bar;
    lv_obj_t *p2_btn_toggle;
    lv_obj_t *p2_lbl_toggle;
    lv_obj_t *p2_btn_reset;

    /* Settings */
    lv_obj_t *cfg_lbl_style;
    lv_obj_t *cfg_lbl_fmt;
    lv_obj_t *cfg_lbl_theme;
    lv_obj_t *cfg_lbl_sync;
    lv_obj_t *cfg_lbl_now;
} app_clock_ctx_t;

static app_clock_ctx_t *s_ctx = NULL;
static volatile bool s_sync_notified = false;

static void set_label_dirty(lv_obj_t *lbl, const char *txt)
{
    if (lbl == NULL || txt == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(lbl);
    if (cur == NULL || strcmp(cur, txt) != 0) {
        lv_label_set_text(lbl, txt);
    }
}

static lv_color_t current_accent(void)
{
    clock_theme_t th = (s_ctx != NULL) ? (clock_theme_t)s_ctx->prefs.theme : CLOCK_THEME_CYAN;
    return lv_color_hex(clock_theme_accent_hex(th));
}

static void on_wifi_time_synced_cb(void)
{
    /* NUNCA tocar em LVGL aqui (executa em task FreeRTOS SNTP) */
    s_sync_notified = true;
}

static void refresh_settings_labels(void)
{
    if (s_ctx == NULL) {
        return;
    }
    char buf[64];
    if (s_ctx->cfg_lbl_style != NULL) {
        snprintf(buf, sizeof(buf), "Estilo: %s",
                 (s_ctx->prefs.face_style == (uint8_t)CLOCK_FACE_ANALOG) ? "Analógico" : "Digital");
        set_label_dirty(s_ctx->cfg_lbl_style, buf);
    }
    if (s_ctx->cfg_lbl_fmt != NULL) {
        snprintf(buf, sizeof(buf), "Formato: %s", s_ctx->prefs.use_24h ? "24h" : "12h");
        set_label_dirty(s_ctx->cfg_lbl_fmt, buf);
    }
    if (s_ctx->cfg_lbl_theme != NULL) {
        snprintf(buf, sizeof(buf), "Tema: %s", clock_theme_name((clock_theme_t)s_ctx->prefs.theme));
        set_label_dirty(s_ctx->cfg_lbl_theme, buf);
    }
    if (s_ctx->cfg_lbl_sync != NULL) {
        const char *st = "Sync SNTP";
        switch (s_ctx->sync_state) {
            case CLOCK_SYNC_PENDING:        st = "Sincronizando..."; break;
            case CLOCK_SYNC_OK:             st = "Sincronizado!"; break;
            case CLOCK_SYNC_SOFTAP_BLOCKED: st = "SoftAP ativo"; break;
            case CLOCK_SYNC_FAILED:         st = "Falha no sync"; break;
            case CLOCK_SYNC_IDLE:
            default:                        break;
        }
        set_label_dirty(s_ctx->cfg_lbl_sync, st);
    }
    if (s_ctx->cfg_lbl_now != NULL) {
        struct tm lt;
        bool valid = clock_time_get_local(&lt, NULL);
        if (valid) {
            char hm[12], sec[8], ampm[8];
            clock_format_time(&lt, s_ctx->prefs.use_24h, false, hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
            snprintf(buf, sizeof(buf), "Hora atual: %s%s%s",
                     hm, (ampm[0] != '\0') ? " " : "", ampm);
        } else {
            snprintf(buf, sizeof(buf), "Hora atual: --:-- (off)");
        }
        set_label_dirty(s_ctx->cfg_lbl_now, buf);
    }
}

static void apply_theme_and_face(void)
{
    if (s_ctx == NULL) {
        return;
    }
    s_ctx->last_hand_sec = -1;
    lv_color_t accent = current_accent();
    bool is_analog = (s_ctx->prefs.face_style == (uint8_t)CLOCK_FACE_ANALOG);

    if (s_ctx->p0_dig_box != NULL) {
        if (is_analog) lv_obj_set_hidden(s_ctx->p0_dig_box, true);
        else lv_obj_set_hidden(s_ctx->p0_dig_box, false);
    }
    if (s_ctx->p0_ana_box != NULL) {
        if (is_analog) lv_obj_set_hidden(s_ctx->p0_ana_box, false);
        else lv_obj_set_hidden(s_ctx->p0_ana_box, true);
    }
    if (s_ctx->p0_lbl_hm != NULL) {
        lv_obj_set_style_text_color(s_ctx->p0_lbl_hm, accent, 0);
    }
    if (s_ctx->p0_lbl_sec != NULL) {
        lv_obj_set_style_text_color(s_ctx->p0_lbl_sec, accent, 0);
        if (s_ctx->prefs.show_seconds) lv_obj_set_hidden(s_ctx->p0_lbl_sec, false);
        else lv_obj_set_hidden(s_ctx->p0_lbl_sec, true);
    }
    if (s_ctx->p0_lbl_ampm != NULL) {
        if (s_ctx->prefs.use_24h) lv_obj_set_hidden(s_ctx->p0_lbl_ampm, true);
        else lv_obj_set_hidden(s_ctx->p0_lbl_ampm, false);
    }
    if (s_ctx->p0_hand_s != NULL) {
        lv_obj_set_style_line_color(s_ctx->p0_hand_s, accent, 0);
        if (s_ctx->prefs.show_seconds) lv_obj_set_hidden(s_ctx->p0_hand_s, false);
        else lv_obj_set_hidden(s_ctx->p0_hand_s, true);
    }
    if (s_ctx->p0_pivot != NULL) {
        lv_obj_set_style_bg_color(s_ctx->p0_pivot, accent, 0);
    }
    if (s_ctx->p0_dial != NULL) {
        lv_obj_set_style_border_color(s_ctx->p0_dial, accent, 0);
    }
    if (s_ctx->p0_ana_info_hm != NULL) {
        lv_obj_set_style_text_color(s_ctx->p0_ana_info_hm, accent, 0);
    }
    if (s_ctx->p1_lbl_time != NULL) {
        lv_obj_set_style_text_color(s_ctx->p1_lbl_time, accent, 0);
    }
    if (s_ctx->p1_badge != NULL) {
        lv_obj_set_style_text_color(s_ctx->p1_badge, accent, 0);
    }
    if (s_ctx->p2_badge != NULL) {
        lv_obj_set_style_text_color(s_ctx->p2_badge, accent, 0);
    }
    if (s_ctx->p2_bar != NULL) {
        lv_obj_set_style_bg_color(s_ctx->p2_bar, accent, LV_PART_INDICATOR);
    }
}

static void refresh_page0(void)
{
    if (s_ctx == NULL || s_ctx->page0 == NULL) {
        return;
    }
    struct tm lt;
    bool valid = false;
    (void)clock_time_get_local(&lt, &valid);
    bool synced = wifi_service_is_time_synced();

    if (s_ctx->p0_sync_lbl != NULL && s_ctx->p0_sync_pill != NULL) {
        const char *pill_txt = synced ? "SYNC" : (valid ? "LOCAL" : "OFF");
        lv_color_t pill_col = synced ? lv_color_hex(0x22C55E)
                            : (valid ? lv_color_hex(0x38BDF8) : lv_color_hex(0xF59E0B));
        set_label_dirty(s_ctx->p0_sync_lbl, pill_txt);
        lv_obj_set_style_text_color(s_ctx->p0_sync_lbl, pill_col, 0);
        lv_obj_set_style_border_color(s_ctx->p0_sync_pill, pill_col, 0);
    }

    char hm[12], sec[8], ampm[8], date_buf[32];
    clock_format_time(&lt, s_ctx->prefs.use_24h, s_ctx->prefs.show_seconds,
                      hm, sizeof(hm), sec, sizeof(sec), ampm, sizeof(ampm));
    clock_format_date_ptbr(&lt, date_buf, sizeof(date_buf));

    set_label_dirty(s_ctx->p0_lbl_hm, hm);
    set_label_dirty(s_ctx->p0_lbl_sec, sec);
    set_label_dirty(s_ctx->p0_lbl_ampm, ampm);
    set_label_dirty(s_ctx->p0_lbl_date, date_buf);
    set_label_dirty(s_ctx->p0_ana_info_hm, hm);
    set_label_dirty(s_ctx->p0_ana_info_date, date_buf);

    if (s_ctx->p0_hand_h != NULL && s_ctx->p0_hand_m != NULL && s_ctx->p0_hand_s != NULL &&
        lt.tm_sec != s_ctx->last_hand_sec) {
        s_ctx->last_hand_sec = lt.tm_sec;
        clock_hands_pts_t pts;
        clock_calc_hands(lt.tm_hour, lt.tm_min, lt.tm_sec,
                         s_ctx->dial_cx, s_ctx->dial_cy,
                         s_ctx->dial_rh, s_ctx->dial_rm, s_ctx->dial_rs, &pts);

        s_ctx->hour_pts[0].x = (lv_value_precise_t)s_ctx->dial_cx;
        s_ctx->hour_pts[0].y = (lv_value_precise_t)s_ctx->dial_cy;
        s_ctx->hour_pts[1].x = (lv_value_precise_t)pts.hx;
        s_ctx->hour_pts[1].y = (lv_value_precise_t)pts.hy;
        lv_line_set_points(s_ctx->p0_hand_h, s_ctx->hour_pts, 2);

        s_ctx->min_pts[0].x = (lv_value_precise_t)s_ctx->dial_cx;
        s_ctx->min_pts[0].y = (lv_value_precise_t)s_ctx->dial_cy;
        s_ctx->min_pts[1].x = (lv_value_precise_t)pts.mx;
        s_ctx->min_pts[1].y = (lv_value_precise_t)pts.my;
        lv_line_set_points(s_ctx->p0_hand_m, s_ctx->min_pts, 2);

        s_ctx->sec_pts[0].x = (lv_value_precise_t)s_ctx->dial_cx;
        s_ctx->sec_pts[0].y = (lv_value_precise_t)s_ctx->dial_cy;
        s_ctx->sec_pts[1].x = (lv_value_precise_t)pts.sx;
        s_ctx->sec_pts[1].y = (lv_value_precise_t)pts.sy;
        lv_line_set_points(s_ctx->p0_hand_s, s_ctx->sec_pts, 2);
    }
}

static void refresh_page1(void)
{
    if (s_ctx == NULL || s_ctx->page1 == NULL) {
        return;
    }
    char buf[24];
    clock_sw_format(s_ctx->sw.elapsed_ms, buf, sizeof(buf));
    set_label_dirty(s_ctx->p1_lbl_time, buf);

    if (s_ctx->p1_lbl_toggle != NULL && s_ctx->p1_btn_toggle != NULL) {
        set_label_dirty(s_ctx->p1_lbl_toggle, s_ctx->sw.running ? "Pausar" : "Iniciar");
        lv_obj_set_style_bg_color(s_ctx->p1_btn_toggle,
                                  s_ctx->sw.running ? lv_color_hex(0xD97706) : lv_color_hex(0x0284C7), 0);
    }

    for (int i = 0; i < CLOCK_MAX_LAPS; i++) {
        if (s_ctx->p1_lbl_laps[i] == NULL) {
            continue;
        }
        if (i < (int)s_ctx->sw.lap_count) {
            char tbuf[16];
            char lbuf[32];
            clock_sw_format(s_ctx->sw.laps_ms[i], tbuf, sizeof(tbuf));
            snprintf(lbuf, sizeof(lbuf), "V%lu  %s", (unsigned long)s_ctx->sw.lap_nums[i], tbuf);
            set_label_dirty(s_ctx->p1_lbl_laps[i], lbuf);
            lv_obj_set_hidden(s_ctx->p1_lbl_laps[i], false);
        } else {
            set_label_dirty(s_ctx->p1_lbl_laps[i], (i == 0) ? "Sem voltas" : "");
            if (i == 0) {
                lv_obj_set_hidden(s_ctx->p1_lbl_laps[i], false);
            } else {
                lv_obj_set_hidden(s_ctx->p1_lbl_laps[i], true);
            }
        }
    }
}

static void refresh_page2(void)
{
    if (s_ctx == NULL || s_ctx->page2 == NULL) {
        return;
    }
    char buf[16];
    clock_tmr_format(s_ctx->tmr.remaining_ms, buf, sizeof(buf));
    set_label_dirty(s_ctx->p2_lbl_time, buf);

    if (s_ctx->p2_bar != NULL) {
        lv_bar_set_value(s_ctx->p2_bar, (int32_t)clock_tmr_progress_pct(&s_ctx->tmr), LV_ANIM_OFF);
    }

    bool fin = s_ctx->tmr.finished;
    bool flash = fin && s_ctx->tmr.flash_phase;

    if (s_ctx->p2_alert_banner != NULL) {
        if (fin) {
            lv_obj_set_hidden(s_ctx->p2_alert_banner, false);
            lv_obj_set_style_bg_color(s_ctx->p2_alert_banner,
                                      flash ? lv_color_hex(0xEF4444) : lv_color_hex(0x7F1D1D), 0);
        } else {
            lv_obj_set_hidden(s_ctx->p2_alert_banner, true);
        }
    }
    if (s_ctx->p2_card != NULL) {
        if (fin) {
            lv_obj_set_style_border_color(s_ctx->p2_card,
                                          flash ? lv_color_hex(0xEF4444) : lv_color_hex(0x450A0A), 0);
            lv_obj_set_style_border_width(s_ctx->p2_card, 2, 0);
        } else {
            lv_obj_set_style_border_color(s_ctx->p2_card, lv_color_hex(0x1E293B), 0);
            lv_obj_set_style_border_width(s_ctx->p2_card, 1, 0);
        }
    }
    if (s_ctx->p2_lbl_time != NULL) {
        lv_obj_set_style_text_color(s_ctx->p2_lbl_time,
                                    fin ? (flash ? lv_color_hex(0xFFFFFF) : lv_color_hex(0xEF4444))
                                        : current_accent(),
                                    0);
    }
    if (s_ctx->p2_lbl_toggle != NULL && s_ctx->p2_btn_toggle != NULL) {
        if (fin) {
            set_label_dirty(s_ctx->p2_lbl_toggle, "Parar");
            lv_obj_set_style_bg_color(s_ctx->p2_btn_toggle, lv_color_hex(0xDC2626), 0);
        } else if (s_ctx->tmr.running) {
            set_label_dirty(s_ctx->p2_lbl_toggle, "Pausar");
            lv_obj_set_style_bg_color(s_ctx->p2_btn_toggle, lv_color_hex(0xD97706), 0);
        } else {
            set_label_dirty(s_ctx->p2_lbl_toggle, "Iniciar");
            lv_obj_set_style_bg_color(s_ctx->p2_btn_toggle, lv_color_hex(0x0284C7), 0);
        }
    }
}

/* ---------- Event handlers ---------- */

static void on_toggle_face_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) {
        return;
    }
    s_ctx->prefs.face_style = (s_ctx->prefs.face_style == (uint8_t)CLOCK_FACE_DIGITAL)
                                  ? (uint8_t)CLOCK_FACE_ANALOG
                                  : (uint8_t)CLOCK_FACE_DIGITAL;
    (void)clock_storage_save_prefs(&s_ctx->prefs);
    apply_theme_and_face();
    refresh_page0();
    refresh_settings_labels();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_sw_toggle_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    clock_sw_toggle(&s_ctx->sw);
    refresh_page1();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_sw_lap_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    (void)clock_sw_lap(&s_ctx->sw);
    refresh_page1();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_sw_reset_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    clock_sw_reset(&s_ctx->sw);
    refresh_page1();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_tmr_preset_clicked(lv_event_t *e)
{
    if (s_ctx == NULL) return;
    uint32_t sec = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    clock_tmr_set_duration_sec(&s_ctx->tmr, sec);
    refresh_page2();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_tmr_adjust_clicked(lv_event_t *e)
{
    if (s_ctx == NULL) return;
    int32_t delta = (int32_t)(intptr_t)lv_event_get_user_data(e);
    clock_tmr_adjust_sec(&s_ctx->tmr, delta);
    refresh_page2();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_tmr_toggle_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    clock_tmr_toggle(&s_ctx->tmr);
    refresh_page2();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_tmr_reset_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    clock_tmr_reset(&s_ctx->tmr);
    refresh_page2();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

/* ---------- Settings handlers ---------- */

static void on_cfg_style_clicked(lv_event_t *e)
{
    on_toggle_face_clicked(e);
}

static void on_cfg_fmt_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    s_ctx->prefs.use_24h = !s_ctx->prefs.use_24h;
    (void)clock_storage_save_prefs(&s_ctx->prefs);
    apply_theme_and_face();
    refresh_page0();
    refresh_settings_labels();
}

static void on_cfg_seconds_changed(lv_event_t *e)
{
    if (s_ctx == NULL) return;
    lv_obj_t *sw = lv_event_get_target_obj(e);
    s_ctx->prefs.show_seconds = lv_obj_has_state(sw, LV_STATE_CHECKED);
    (void)clock_storage_save_prefs(&s_ctx->prefs);
    apply_theme_and_face();
    refresh_page0();
}

static void on_cfg_keep_on_changed(lv_event_t *e)
{
    if (s_ctx == NULL) return;
    lv_obj_t *sw = lv_event_get_target_obj(e);
    s_ctx->prefs.keep_screen_on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    (void)clock_storage_save_prefs(&s_ctx->prefs);
}

static void on_cfg_theme_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    s_ctx->prefs.theme = (uint8_t)((s_ctx->prefs.theme + 1U) % (uint8_t)CLOCK_THEME_COUNT);
    (void)clock_storage_save_prefs(&s_ctx->prefs);
    apply_theme_and_face();
    refresh_page0();
    refresh_page1();
    refresh_page2();
    refresh_settings_labels();
}

static void on_cfg_sync_clicked(lv_event_t *e)
{
    (void)e;
    if (s_ctx == NULL) return;
    if (wifi_service_is_softap_active()) {
        s_ctx->sync_state = CLOCK_SYNC_SOFTAP_BLOCKED;
    } else if (wifi_service_request_sntp_sync_now()) {
        s_ctx->sync_state = s_sync_notified ? CLOCK_SYNC_OK : CLOCK_SYNC_PENDING;
        if (s_sync_notified) {
            s_sync_notified = false;
        }
    } else {
        s_ctx->sync_state = CLOCK_SYNC_FAILED;
    }
    refresh_settings_labels();
    refresh_page0();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

static void on_cfg_adjust_time_clicked(lv_event_t *e)
{
    if (s_ctx == NULL) return;
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    int dh = (packed == 1) ? 1 : (packed == -1) ? -1 : 0;
    int dm = (packed == 60) ? 1 : (packed == -60) ? -1 : 0;
    (void)clock_time_adjust_hm(dh, dm);
    s_ctx->last_hand_sec = -1;
    refresh_page0();
    refresh_settings_labels();
    if (s_ctx->api && s_ctx->api->notify_activity) s_ctx->api->notify_activity();
}

/* ---------- Lifecycle callbacks ---------- */

static void clock_on_periodic_tick(uint32_t dt_ms);

static void clock_ui_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_ctx == NULL) {
        return;
    }
    uint32_t now = lv_tick_get();
    uint32_t dt = (uint32_t)(now - s_ctx->last_lv_tick_ms);
    s_ctx->last_lv_tick_ms = now;
    if (dt > 2000U) {
        dt = 2000U;
    }
    if (dt > 0U) {
        clock_on_periodic_tick(dt);
    }
}

static bool clock_on_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = calloc(1, sizeof(app_clock_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Out of memory allocating app_clock context");
        return false;
    }
    s_ctx->api = api;
    s_ctx->last_hand_sec = -1;
    s_sync_notified = false;
    (void)clock_storage_load_prefs(&s_ctx->prefs);
    clock_sw_reset(&s_ctx->sw);
    clock_tmr_init(&s_ctx->tmr, CLOCK_TIMER_DEFAULT_SEC);
    wifi_service_register_time_sync_cb(on_wifi_time_synced_cb);

    if (lv_is_initialized()) {
        s_ctx->last_lv_tick_ms = lv_tick_get();
        s_ctx->ui_timer = lv_timer_create(clock_ui_timer_cb, 100, NULL);
    }

    ESP_LOGI(TAG, "app_clock started (ctx=%u B, face=%u, keep_on=%d)",
             (unsigned)sizeof(app_clock_ctx_t),
             (unsigned)s_ctx->prefs.face_style,
             (int)s_ctx->prefs.keep_screen_on);
    return true;
}

static void clock_on_stop(void)
{
    if (s_ctx == NULL) {
        return;
    }
    if (s_ctx->ui_timer != NULL) {
        lv_timer_delete(s_ctx->ui_timer);
        s_ctx->ui_timer = NULL;
    }
    wifi_service_unregister_time_sync_cb(on_wifi_time_synced_cb);
    s_sync_notified = false;
    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_clock stopped and freed");
}

/* ---------- UI helpers ---------- */

static lv_obj_t *create_small_btn(lv_obj_t *parent,
                                  int w,
                                  int h,
                                  const char *txt,
                                  uint32_t bg_hex,
                                  lv_event_cb_t cb,
                                  void *user_data,
                                  lv_obj_t **out_lbl)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_radius(btn, 8, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(0x334155), 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xF8FAFC), 0);
    lv_obj_center(lbl);
    if (out_lbl != NULL) {
        *out_lbl = lbl;
    }
    return btn;
}

static void build_page0(lv_obj_t *parent, bool narrow, int32_t disp_w, int32_t disp_h)
{
    s_ctx->page0 = parent;
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    /* Top badge + sync pill */
    lv_obj_t *badge = lv_label_create(parent);
    lv_label_set_text(badge, "RELÓGIO  |  1/3");
    lv_obj_set_style_text_font(badge, &ui_font_10, 0);
    lv_obj_set_style_text_color(badge, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(badge, LV_ALIGN_TOP_LEFT, 10, 8);

    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_set_size(pill, 48, 18);
    lv_obj_align(pill, LV_ALIGN_TOP_RIGHT, -10, 5);
    lv_obj_set_style_bg_color(pill, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_border_width(pill, 1, 0);
    lv_obj_set_style_border_color(pill, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_radius(pill, 9, 0);
    lv_obj_set_style_pad_all(pill, 0, 0);
    lv_obj_set_scrollable(pill, false);
    s_ctx->p0_sync_pill = pill;

    lv_obj_t *pill_lbl = lv_label_create(pill);
    lv_label_set_text(pill_lbl, "LOCAL");
    lv_obj_set_style_text_font(pill_lbl, &ui_font_10, 0);
    lv_obj_center(pill_lbl);
    s_ctx->p0_sync_lbl = pill_lbl;

    /* Area clicavel do mostrador (alterna Digital <-> Analógico) */
    int face_w = disp_w - 16;
    int face_h = disp_h - 32;
    lv_obj_t *face = lv_button_create(parent);
    lv_obj_set_size(face, face_w, face_h);
    lv_obj_align(face, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_color(face, lv_color_hex(0x080D18), 0);
    lv_obj_set_style_bg_color(face, lv_color_hex(0x111C33), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(face, 1, 0);
    lv_obj_set_style_border_color(face, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(face, 12, 0);
    lv_obj_set_style_pad_all(face, 0, 0);
    lv_obj_set_style_shadow_width(face, 0, 0);
    lv_obj_set_scrollable(face, false);
    lv_obj_add_event_cb(face, on_toggle_face_clicked, LV_EVENT_CLICKED, NULL);
    s_ctx->p0_face_btn = face;

    /* ---- Digital face ---- */
    lv_obj_t *dig = lv_obj_create(face);
    lv_obj_set_size(dig, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(dig, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(dig, 0, 0);
    lv_obj_set_style_pad_all(dig, 0, 0);
    lv_obj_set_scrollable(dig, false);
    lv_obj_set_clickable(dig, false);
    s_ctx->p0_dig_box = dig;

    lv_obj_t *hm_row = lv_obj_create(dig);
    lv_obj_set_size(hm_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(hm_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hm_row, 0, 0);
    lv_obj_set_style_pad_all(hm_row, 0, 0);
    lv_obj_set_style_pad_column(hm_row, 4, 0);
    lv_obj_set_style_pad_row(hm_row, 2, 0);
    lv_obj_set_flex_flow(hm_row, narrow ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hm_row, LV_FLEX_ALIGN_CENTER,
                          narrow ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(hm_row, false);
    lv_obj_set_clickable(hm_row, false);
    lv_obj_align(hm_row, LV_ALIGN_CENTER, 0, narrow ? -26 : -14);

    lv_obj_t *lbl_hm = lv_label_create(hm_row);
    lv_label_set_text(lbl_hm, "--:--");
    lv_obj_set_style_text_font(lbl_hm, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(lbl_hm, current_accent(), 0);
    s_ctx->p0_lbl_hm = lbl_hm;

    lv_obj_t *side_col = lv_obj_create(hm_row);
    lv_obj_set_size(side_col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(side_col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(side_col, 0, 0);
    lv_obj_set_style_pad_all(side_col, 0, 0);
    lv_obj_set_style_pad_row(side_col, 1, 0);
    lv_obj_set_style_pad_column(side_col, 6, 0);
    lv_obj_set_flex_flow(side_col, narrow ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(side_col,
                          narrow ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_END,
                          narrow ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(side_col, false);
    lv_obj_set_clickable(side_col, false);

    lv_obj_t *lbl_ampm = lv_label_create(side_col);
    lv_label_set_text(lbl_ampm, "");
    lv_obj_set_style_text_font(lbl_ampm, &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl_ampm, lv_color_hex(0x94A3B8), 0);
    s_ctx->p0_lbl_ampm = lbl_ampm;

    lv_obj_t *lbl_sec = lv_label_create(side_col);
    lv_label_set_text(lbl_sec, ":00");
    lv_obj_set_style_text_font(lbl_sec, narrow ? &ui_font_16 : &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(lbl_sec, current_accent(), 0);
    s_ctx->p0_lbl_sec = lbl_sec;

    lv_obj_t *lbl_date = lv_label_create(dig);
    lv_label_set_text(lbl_date, "---, -- --- ----");
    lv_obj_set_style_text_font(lbl_date, &ui_font_14, 0);
    lv_obj_set_style_text_color(lbl_date, lv_color_hex(0xE2E8F0), 0);
    lv_obj_align(lbl_date, LV_ALIGN_CENTER, 0, narrow ? 34 : 28);
    s_ctx->p0_lbl_date = lbl_date;

    lv_obj_t *lbl_hint = lv_label_create(dig);
    lv_label_set_text(lbl_hint, "Toque: Analógico");
    lv_obj_set_style_text_font(lbl_hint, &ui_font_10, 0);
    lv_obj_set_style_text_color(lbl_hint, lv_color_hex(0x64748B), 0);
    lv_obj_align(lbl_hint, LV_ALIGN_BOTTOM_MID, 0, -8);
    s_ctx->p0_lbl_hint = lbl_hint;

    /* ---- Analog face ---- */
    lv_obj_t *ana = lv_obj_create(face);
    lv_obj_set_size(ana, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(ana, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ana, 0, 0);
    lv_obj_set_style_pad_all(ana, 0, 0);
    lv_obj_set_scrollable(ana, false);
    lv_obj_set_clickable(ana, false);
    s_ctx->p0_ana_box = ana;

    int dial_sz = narrow ? 136 : 122;
    s_ctx->dial_cx = dial_sz / 2;
    s_ctx->dial_cy = dial_sz / 2;
    s_ctx->dial_rh = (dial_sz * 27) / 100;
    s_ctx->dial_rm = (dial_sz * 38) / 100;
    s_ctx->dial_rs = (dial_sz * 43) / 100;

    lv_obj_t *dial = lv_obj_create(ana);
    lv_obj_set_size(dial, dial_sz, dial_sz);
    if (narrow) {
        lv_obj_align(dial, LV_ALIGN_TOP_MID, 0, 26);
    } else {
        lv_obj_align(dial, LV_ALIGN_LEFT_MID, 14, 0);
    }
    lv_obj_set_style_radius(dial, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dial, lv_color_hex(0x0B1222), 0);
    lv_obj_set_style_border_width(dial, 2, 0);
    lv_obj_set_style_border_color(dial, current_accent(), 0);
    lv_obj_set_style_pad_all(dial, 0, 0);
    lv_obj_set_scrollable(dial, false);
    lv_obj_set_clickable(dial, false);
    s_ctx->p0_dial = dial;

    lv_obj_t *scale = lv_scale_create(dial);
    lv_obj_set_size(scale, dial_sz - 6, dial_sz - 6);
    lv_obj_center(scale);
    lv_scale_set_mode(scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(scale, 0, 60);
    lv_scale_set_total_tick_count(scale, 61);
    lv_scale_set_major_tick_every(scale, 5);
    lv_scale_set_angle_range(scale, 360);
    lv_scale_set_rotation(scale, 270);
    lv_scale_set_label_show(scale, false);
    lv_obj_set_style_arc_width(scale, 0, LV_PART_MAIN);
    lv_obj_set_style_length(scale, 7, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(scale, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(scale, lv_color_hex(0xE2E8F0), LV_PART_INDICATOR);
    lv_obj_set_style_length(scale, 3, LV_PART_ITEMS);
    lv_obj_set_style_line_width(scale, 1, LV_PART_ITEMS);
    lv_obj_set_style_line_color(scale, lv_color_hex(0x475569), LV_PART_ITEMS);
    lv_obj_set_clickable(scale, false);
    s_ctx->p0_scale = scale;

    /* Ponteiros (hora, minuto, segundo) */
    lv_obj_t *hh = lv_line_create(dial);
    lv_obj_set_size(hh, dial_sz, dial_sz);
    lv_obj_align(hh, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_line_width(hh, 4, 0);
    lv_obj_set_style_line_rounded(hh, true, 0);
    lv_obj_set_style_line_color(hh, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_clickable(hh, false);
    s_ctx->p0_hand_h = hh;

    lv_obj_t *mm = lv_line_create(dial);
    lv_obj_set_size(mm, dial_sz, dial_sz);
    lv_obj_align(mm, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_line_width(mm, 3, 0);
    lv_obj_set_style_line_rounded(mm, true, 0);
    lv_obj_set_style_line_color(mm, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_clickable(mm, false);
    s_ctx->p0_hand_m = mm;

    lv_obj_t *ss = lv_line_create(dial);
    lv_obj_set_size(ss, dial_sz, dial_sz);
    lv_obj_align(ss, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_line_width(ss, 2, 0);
    lv_obj_set_style_line_rounded(ss, true, 0);
    lv_obj_set_style_line_color(ss, current_accent(), 0);
    lv_obj_set_clickable(ss, false);
    s_ctx->p0_hand_s = ss;

    lv_obj_t *pivot = lv_obj_create(dial);
    lv_obj_set_size(pivot, 8, 8);
    lv_obj_center(pivot);
    lv_obj_set_style_radius(pivot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pivot, current_accent(), 0);
    lv_obj_set_style_border_width(pivot, 0, 0);
    lv_obj_set_clickable(pivot, false);
    s_ctx->p0_pivot = pivot;

    /* Painel informativo lateral/inferior do mostrador analogico */
    lv_obj_t *info_hm = lv_label_create(ana);
    lv_label_set_text(info_hm, "--:--");
    lv_obj_set_style_text_font(info_hm, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(info_hm, current_accent(), 0);
    if (narrow) lv_obj_align(info_hm, LV_ALIGN_TOP_MID, 0, 178);
    else lv_obj_align(info_hm, LV_ALIGN_RIGHT_MID, -22, -22);
    s_ctx->p0_ana_info_hm = info_hm;

    lv_obj_t *info_date = lv_label_create(ana);
    lv_label_set_text(info_date, "---, -- --- ----");
    lv_obj_set_style_text_font(info_date, &ui_font_12, 0);
    lv_obj_set_style_text_color(info_date, lv_color_hex(0xE2E8F0), 0);
    if (narrow) lv_obj_align(info_date, LV_ALIGN_TOP_MID, 0, 212);
    else lv_obj_align(info_date, LV_ALIGN_RIGHT_MID, -16, 10);
    s_ctx->p0_ana_info_date = info_date;

    lv_obj_t *info_hint = lv_label_create(ana);
    lv_label_set_text(info_hint, "Toque: Digital");
    lv_obj_set_style_text_font(info_hint, &ui_font_10, 0);
    lv_obj_set_style_text_color(info_hint, lv_color_hex(0x64748B), 0);
    if (narrow) lv_obj_align(info_hint, LV_ALIGN_BOTTOM_MID, 0, -10);
    else lv_obj_align(info_hint, LV_ALIGN_RIGHT_MID, -28, 38);
    s_ctx->p0_ana_info_hint = info_hint;

    apply_theme_and_face();
    refresh_page0();
}

static void build_page1(lv_obj_t *parent, bool narrow, int32_t disp_w, int32_t disp_h)
{
    (void)disp_h;
    s_ctx->page1 = parent;
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    lv_obj_t *badge = lv_label_create(parent);
    lv_label_set_text(badge, "CRONÔMETRO  |  2/3");
    lv_obj_set_style_text_font(badge, &ui_font_10, 0);
    lv_obj_set_style_text_color(badge, current_accent(), 0);
    lv_obj_align(badge, LV_ALIGN_TOP_LEFT, 10, 8);
    s_ctx->p1_badge = badge;

    lv_obj_t *lbl_time = lv_label_create(parent);
    lv_label_set_text(lbl_time, "00:00.0");
    lv_obj_set_style_text_font(lbl_time, narrow ? &lv_font_montserrat_24 : &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(lbl_time, current_accent(), 0);
    lv_obj_align(lbl_time, LV_ALIGN_TOP_MID, 0, narrow ? 42 : 28);
    s_ctx->p1_lbl_time = lbl_time;

    /* Lista compacta de voltas */
    lv_obj_t *lap_row = lv_obj_create(parent);
    lv_obj_set_size(lap_row, disp_w - 20, narrow ? 64 : 24);
    lv_obj_align(lap_row, LV_ALIGN_TOP_MID, 0, narrow ? 88 : 88);
    lv_obj_set_style_bg_color(lap_row, lv_color_hex(0x0B1222), 0);
    lv_obj_set_style_border_width(lap_row, 1, 0);
    lv_obj_set_style_border_color(lap_row, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(lap_row, 8, 0);
    lv_obj_set_style_pad_hor(lap_row, 8, 0);
    lv_obj_set_style_pad_ver(lap_row, 2, 0);
    lv_obj_set_flex_flow(lap_row, narrow ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(lap_row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(lap_row, false);

    for (int i = 0; i < CLOCK_MAX_LAPS; i++) {
        lv_obj_t *ll = lv_label_create(lap_row);
        lv_label_set_text(ll, (i == 0) ? "Sem voltas" : "");
        lv_obj_set_style_text_font(ll, &ui_font_10, 0);
        lv_obj_set_style_text_color(ll, lv_color_hex(0xCBD5E1), 0);
        if (i > 0) lv_obj_set_hidden(ll, true);
        s_ctx->p1_lbl_laps[i] = ll;
    }

    /* Botoes: Iniciar/Pausar, Volta, Zerar */
    lv_obj_t *btn_row = lv_obj_create(parent);
    lv_obj_set_size(btn_row, disp_w - 16, narrow ? 132 : 44);
    lv_obj_align(btn_row, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btn_row, 0, 0);
    lv_obj_set_style_pad_all(btn_row, 0, 0);
    lv_obj_set_style_pad_column(btn_row, 8, 0);
    lv_obj_set_style_pad_row(btn_row, 8, 0);
    lv_obj_set_flex_flow(btn_row, narrow ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(btn_row, false);

    int bw = narrow ? 138 : 94;
    int bh = narrow ? 36 : 38;
    s_ctx->p1_btn_toggle = create_small_btn(btn_row, bw, bh, "Iniciar", 0x0284C7,
                                            on_sw_toggle_clicked, NULL, &s_ctx->p1_lbl_toggle);
    s_ctx->p1_btn_lap = create_small_btn(btn_row, bw, bh, "Volta", 0x1E293B,
                                         on_sw_lap_clicked, NULL, NULL);
    s_ctx->p1_btn_reset = create_small_btn(btn_row, bw, bh, "Zerar", 0x1E293B,
                                           on_sw_reset_clicked, NULL, NULL);

    refresh_page1();
}

static void build_page2(lv_obj_t *parent, bool narrow, int32_t disp_w, int32_t disp_h)
{
    s_ctx->page2 = parent;
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_scrollable(parent, false);

    lv_obj_t *badge = lv_label_create(parent);
    lv_label_set_text(badge, "TEMPORIZADOR  |  3/3");
    lv_obj_set_style_text_font(badge, &ui_font_10, 0);
    lv_obj_set_style_text_color(badge, current_accent(), 0);
    lv_obj_align(badge, LV_ALIGN_TOP_LEFT, 10, 8);
    s_ctx->p2_badge = badge;

    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, disp_w - 16, disp_h - 32);
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x080D18), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 6, 0);
    lv_obj_set_scrollable(card, false);
    s_ctx->p2_card = card;

    /* Banner de alerta visual (pisca quando chega a 00:00) */
    lv_obj_t *banner = lv_obj_create(card);
    lv_obj_set_size(banner, lv_pct(100), 20);
    lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(banner, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_border_width(banner, 0, 0);
    lv_obj_set_style_radius(banner, 6, 0);
    lv_obj_set_style_pad_all(banner, 0, 0);
    lv_obj_set_scrollable(banner, false);
    lv_obj_set_hidden(banner, true);
    s_ctx->p2_alert_banner = banner;

    lv_obj_t *albl = lv_label_create(banner);
    lv_label_set_text(albl, "TEMPO ESGOTADO!");
    lv_obj_set_style_text_font(albl, &ui_font_10, 0);
    lv_obj_set_style_text_color(albl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(albl);
    s_ctx->p2_alert_lbl = albl;

    /* Display MM:SS + -1m / +1m */
    lv_obj_t *top_row = lv_obj_create(card);
    lv_obj_set_size(top_row, lv_pct(100), narrow ? 58 : 50);
    lv_obj_align(top_row, LV_ALIGN_TOP_MID, 0, narrow ? 28 : 16);
    lv_obj_set_style_bg_opa(top_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top_row, 0, 0);
    lv_obj_set_style_pad_all(top_row, 0, 0);
    lv_obj_set_flex_flow(top_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(top_row, false);

    (void)create_small_btn(top_row, narrow ? 32 : 48, 32, "-1m", 0x1E293B,
                           on_tmr_adjust_clicked, (void *)(intptr_t)-60, NULL);

    lv_obj_t *lbl_time = lv_label_create(top_row);
    lv_label_set_text(lbl_time, "05:00");
    lv_obj_set_style_text_font(lbl_time, narrow ? &lv_font_montserrat_24 : &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(lbl_time, current_accent(), 0);
    s_ctx->p2_lbl_time = lbl_time;

    (void)create_small_btn(top_row, narrow ? 32 : 48, 32, "+1m", 0x1E293B,
                           on_tmr_adjust_clicked, (void *)(intptr_t)60, NULL);

    /* Barra de progresso */
    lv_obj_t *bar = lv_bar_create(card);
    lv_obj_set_size(bar, lv_pct(96), 6);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, narrow ? 96 : 69);
    lv_bar_set_range(bar, 0, 100);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x1E293B), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, current_accent(), LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, 3, LV_PART_INDICATOR);
    s_ctx->p2_bar = bar;

    /* Presets rapidos: 1m, 5m, 10m, 15m */
    lv_obj_t *preset_row = lv_obj_create(card);
    lv_obj_set_size(preset_row, lv_pct(100), narrow ? 72 : 28);
    lv_obj_align(preset_row, LV_ALIGN_TOP_MID, 0, narrow ? 116 : 80);
    lv_obj_set_style_bg_opa(preset_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(preset_row, 0, 0);
    lv_obj_set_style_pad_all(preset_row, 0, 0);
    lv_obj_set_style_pad_column(preset_row, 6, 0);
    lv_obj_set_style_pad_row(preset_row, 6, 0);
    lv_obj_set_flex_flow(preset_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(preset_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(preset_row, false);

    static const uint32_t k_preset_sec[4] = {60U, 300U, 600U, 900U};
    static const char *const k_preset_txt[4] = {"1m", "5m", "10m", "15m"};
    for (int i = 0; i < 4; i++) {
        (void)create_small_btn(preset_row, narrow ? 62 : 66, 26, k_preset_txt[i], 0x0F172A,
                               on_tmr_preset_clicked, (void *)(uintptr_t)k_preset_sec[i], NULL);
    }

    /* Acoes: Iniciar/Pausar/Parar, Zerar */
    lv_obj_t *act_row = lv_obj_create(card);
    lv_obj_set_size(act_row, lv_pct(100), narrow ? 80 : 34);
    lv_obj_align(act_row, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_bg_opa(act_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(act_row, 0, 0);
    lv_obj_set_style_pad_all(act_row, 0, 0);
    lv_obj_set_style_pad_column(act_row, 8, 0);
    lv_obj_set_style_pad_row(act_row, 6, 0);
    lv_obj_set_flex_flow(act_row, narrow ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(act_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(act_row, false);

    int abw = narrow ? 132 : 132;
    int abh = narrow ? 34 : 30;
    s_ctx->p2_btn_toggle = create_small_btn(act_row, abw, abh, "Iniciar", 0x0284C7,
                                            on_tmr_toggle_clicked, NULL, &s_ctx->p2_lbl_toggle);
    s_ctx->p2_btn_reset = create_small_btn(act_row, abw, abh, "Zerar", 0x1E293B,
                                           on_tmr_reset_clicked, NULL, NULL);

    refresh_page2();
}

static void clock_on_create_page(uint8_t page_index, lv_obj_t *parent)
{
    if (s_ctx == NULL || parent == NULL) {
        return;
    }
    lv_display_t *disp = lv_display_get_default();
    int32_t w = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t h = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    bool narrow = (w < h);
    s_ctx->active_page = page_index;

    if (page_index == 0U) {
        build_page0(parent, narrow, w, h);
    } else if (page_index == 1U) {
        build_page1(parent, narrow, w, h);
    } else if (page_index == 2U) {
        build_page2(parent, narrow, w, h);
    }
}

static void clock_on_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0U) {
        s_ctx->page0 = NULL;
        s_ctx->p0_sync_pill = NULL;
        s_ctx->p0_sync_lbl = NULL;
        s_ctx->p0_face_btn = NULL;
        s_ctx->p0_dig_box = NULL;
        s_ctx->p0_lbl_hm = NULL;
        s_ctx->p0_lbl_sec = NULL;
        s_ctx->p0_lbl_ampm = NULL;
        s_ctx->p0_lbl_date = NULL;
        s_ctx->p0_lbl_hint = NULL;
        s_ctx->p0_ana_box = NULL;
        s_ctx->p0_dial = NULL;
        s_ctx->p0_scale = NULL;
        s_ctx->p0_hand_h = NULL;
        s_ctx->p0_hand_m = NULL;
        s_ctx->p0_hand_s = NULL;
        s_ctx->p0_pivot = NULL;
        s_ctx->p0_ana_info_hm = NULL;
        s_ctx->p0_ana_info_date = NULL;
        s_ctx->p0_ana_info_hint = NULL;
    } else if (page_index == 1U) {
        s_ctx->page1 = NULL;
        s_ctx->p1_badge = NULL;
        s_ctx->p1_lbl_time = NULL;
        s_ctx->p1_btn_toggle = NULL;
        s_ctx->p1_lbl_toggle = NULL;
        s_ctx->p1_btn_lap = NULL;
        s_ctx->p1_btn_reset = NULL;
        for (int i = 0; i < CLOCK_MAX_LAPS; i++) {
            s_ctx->p1_lbl_laps[i] = NULL;
        }
    } else if (page_index == 2U) {
        s_ctx->page2 = NULL;
        s_ctx->p2_card = NULL;
        s_ctx->p2_badge = NULL;
        s_ctx->p2_alert_banner = NULL;
        s_ctx->p2_alert_lbl = NULL;
        s_ctx->p2_lbl_time = NULL;
        s_ctx->p2_bar = NULL;
        s_ctx->p2_btn_toggle = NULL;
        s_ctx->p2_lbl_toggle = NULL;
        s_ctx->p2_btn_reset = NULL;
    }
}

static void clock_on_open_settings(lv_obj_t *parent)
{
    if (s_ctx == NULL || parent == NULL) {
        return;
    }
    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, lv_pct(100), lv_pct(100));

    lv_obj_t *btn_style = ui_flex_list_add_button(list, LV_SYMBOL_EYE_OPEN, "Estilo: Digital");
    s_ctx->cfg_lbl_style = lv_obj_get_child(btn_style, 1);
    lv_obj_add_event_cb(btn_style, on_cfg_style_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_fmt = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH, "Formato: 24h");
    s_ctx->cfg_lbl_fmt = lv_obj_get_child(btn_fmt, 1);
    lv_obj_add_event_cb(btn_fmt, on_cfg_fmt_clicked, LV_EVENT_CLICKED, NULL);

    (void)ui_flex_list_add_switch(list, "Exibir segundos", s_ctx->prefs.show_seconds,
                                  on_cfg_seconds_changed, NULL);
    (void)ui_flex_list_add_switch(list, "Tela sempre ativa", s_ctx->prefs.keep_screen_on,
                                  on_cfg_keep_on_changed, NULL);

    lv_obj_t *btn_theme = ui_flex_list_add_button(list, LV_SYMBOL_TINT, "Tema: Ciano");
    s_ctx->cfg_lbl_theme = lv_obj_get_child(btn_theme, 1);
    lv_obj_add_event_cb(btn_theme, on_cfg_theme_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_sync = ui_flex_list_add_button(list, LV_SYMBOL_WIFI, "Sync SNTP");
    s_ctx->cfg_lbl_sync = lv_obj_get_child(btn_sync, 1);
    lv_obj_add_event_cb(btn_sync, on_cfg_sync_clicked, LV_EVENT_CLICKED, NULL);

    /* Leitura ao vivo + ajuste manual offline */
    lv_obj_t *now_row = ui_flex_list_add_button(list, LV_SYMBOL_BELL, "Hora atual: --:--");
    s_ctx->cfg_lbl_now = lv_obj_get_child(now_row, 1);
    lv_obj_set_clickable(now_row, false);

    lv_obj_t *b_hp = ui_flex_list_add_button(list, LV_SYMBOL_PLUS, "Hora +1h");
    lv_obj_add_event_cb(b_hp, on_cfg_adjust_time_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    lv_obj_t *b_hm = ui_flex_list_add_button(list, LV_SYMBOL_MINUS, "Hora -1h");
    lv_obj_add_event_cb(b_hm, on_cfg_adjust_time_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    lv_obj_t *b_mp = ui_flex_list_add_button(list, LV_SYMBOL_PLUS, "Minuto +1m");
    lv_obj_add_event_cb(b_mp, on_cfg_adjust_time_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)60);

    lv_obj_t *b_mm = ui_flex_list_add_button(list, LV_SYMBOL_MINUS, "Minuto -1m");
    lv_obj_add_event_cb(b_mm, on_cfg_adjust_time_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)-60);

    refresh_settings_labels();
}

static void clock_on_close_settings(void)
{
    if (s_ctx == NULL) {
        return;
    }
    s_ctx->cfg_lbl_style = NULL;
    s_ctx->cfg_lbl_fmt = NULL;
    s_ctx->cfg_lbl_theme = NULL;
    s_ctx->cfg_lbl_sync = NULL;
    s_ctx->cfg_lbl_now = NULL;
}

static bool clock_wants_keep_screen_on(void)
{
    if (s_ctx == NULL) {
        return false;
    }
    return (s_ctx->prefs.keep_screen_on || s_ctx->tmr.finished);
}

static void clock_on_periodic_tick(uint32_t dt_ms)
{
    if (s_ctx == NULL) {
        return;
    }
    s_ctx->tick_count++;

    if (s_sync_notified) {
        s_sync_notified = false;
        s_ctx->sync_state = CLOCK_SYNC_OK;
        refresh_settings_labels();
    }

    clock_sw_tick(&s_ctx->sw, dt_ms);
    bool tmr_rang = clock_tmr_tick(&s_ctx->tmr, dt_ms);
    if (tmr_rang && s_ctx->api && s_ctx->api->notify_activity) {
        s_ctx->api->notify_activity();
    }

    refresh_page0();
    refresh_page1();
    refresh_page2();
    if (s_ctx->cfg_lbl_now != NULL) {
        refresh_settings_labels();
    }
}

static bool clock_on_hid_event(const hid_event_t *ev)
{
    if (s_ctx == NULL || ev == NULL) {
        return false;
    }
    if (s_ctx->tmr.finished &&
        (ev->action == HID_ACTION_ENTER || ev->action == HID_ACTION_BACK)) {
        clock_tmr_dismiss_alarm(&s_ctx->tmr);
        refresh_page2();
        return true;
    }
    return false;
}

static const app_desc_t s_clock_desc = {
    .id = "app_clock",
    .name = "Relógio",
    .subtitle = "Hora & Timer",
    .icon_symbol = LV_SYMBOL_BELL,
    .accent_color_hex = 0x38BDF8,
    .page_count = 3,
    .capture_touch_gestures = false,
    .on_start = clock_on_start,
    .on_stop = clock_on_stop,
    .on_create_page = clock_on_create_page,
    .on_destroy_page = clock_on_destroy_page,
    .on_open_settings = clock_on_open_settings,
    .on_close_settings = clock_on_close_settings,
    .on_orientation_changed = NULL,
    .wants_keep_screen_on = clock_wants_keep_screen_on,
    .on_periodic_tick = clock_on_periodic_tick,
    .on_hid_event = clock_on_hid_event,
};

const app_desc_t *app_clock_get_desc(void)
{
    return &s_clock_desc;
}

bool app_clock_is_running(void)
{
    return (s_ctx != NULL);
}

clock_face_style_t app_clock_get_face_style(void)
{
    return (s_ctx != NULL) ? (clock_face_style_t)s_ctx->prefs.face_style : CLOCK_FACE_DIGITAL;
}

uint32_t app_clock_get_tick_count(void)
{
    return (s_ctx != NULL) ? s_ctx->tick_count : 0U;
}

uint32_t app_clock_get_stopwatch_ms(void)
{
    return (s_ctx != NULL) ? s_ctx->sw.elapsed_ms : 0U;
}

bool app_clock_is_stopwatch_running(void)
{
    return (s_ctx != NULL) ? s_ctx->sw.running : false;
}

uint32_t app_clock_get_timer_remaining_ms(void)
{
    return (s_ctx != NULL) ? s_ctx->tmr.remaining_ms : 0U;
}

bool app_clock_is_timer_finished(void)
{
    return (s_ctx != NULL) ? s_ctx->tmr.finished : false;
}

void app_clock_test_toggle_stopwatch(void)
{
    if (s_ctx == NULL) return;
    clock_sw_toggle(&s_ctx->sw);
    refresh_page1();
}

void app_clock_test_lap_stopwatch(void)
{
    if (s_ctx == NULL) return;
    (void)clock_sw_lap(&s_ctx->sw);
    refresh_page1();
}

void app_clock_test_reset_stopwatch(void)
{
    if (s_ctx == NULL) return;
    clock_sw_reset(&s_ctx->sw);
    refresh_page1();
}

void app_clock_test_set_timer_sec(uint32_t sec)
{
    if (s_ctx == NULL) return;
    clock_tmr_set_duration_sec(&s_ctx->tmr, sec);
    refresh_page2();
}

void app_clock_test_toggle_timer(void)
{
    if (s_ctx == NULL) return;
    clock_tmr_toggle(&s_ctx->tmr);
    refresh_page2();
}

void app_clock_test_dismiss_timer(void)
{
    if (s_ctx == NULL) return;
    clock_tmr_dismiss_alarm(&s_ctx->tmr);
    refresh_page2();
}

void app_clock_test_toggle_face(void)
{
    if (s_ctx == NULL) return;
    s_ctx->prefs.face_style = (s_ctx->prefs.face_style == (uint8_t)CLOCK_FACE_DIGITAL)
                                  ? (uint8_t)CLOCK_FACE_ANALOG
                                  : (uint8_t)CLOCK_FACE_DIGITAL;
    (void)clock_storage_save_prefs(&s_ctx->prefs);
    apply_theme_and_face();
    refresh_page0();
    refresh_settings_labels();
}
