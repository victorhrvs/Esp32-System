#include "ota_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ota_service.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ui_fonts.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_timer.h"
#include "ui_fonts.h"
#endif

static const char *TAG = "ota_screen";

#ifndef HOST_TESTING

static lv_timer_t *s_timer = NULL;
static lv_obj_t *s_card_ready = NULL;
static lv_obj_t *s_lbl_ssid = NULL;
static lv_obj_t *s_lbl_pass = NULL;
static lv_obj_t *s_lbl_url = NULL;
static lv_obj_t *s_lbl_pin = NULL;
static lv_obj_t *s_lbl_timer = NULL;

static lv_obj_t *s_card_status = NULL;
static lv_obj_t *s_lbl_status = NULL;
static lv_obj_t *s_bar = NULL;
static lv_obj_t *s_lbl_prog = NULL;
static lv_obj_t *s_btn_restart = NULL;

static char s_cache_ssid[48] = {0};
static char s_cache_pass[48] = {0};
static char s_cache_pin[32] = {0};
static char s_cache_timer[48] = {0};
static char s_cache_status[80] = {0};
static char s_cache_prog[48] = {0};
static bool s_narrow = false;

static void set_lbl(lv_obj_t *lbl, char *cache, size_t sz, const char *txt)
{
    if (lbl == NULL || txt == NULL) {
        return;
    }
    if (strcmp(cache, txt) != 0) {
        snprintf(cache, sz, "%s", txt);
        lv_label_set_text(lbl, cache);
    }
}

static uint32_t screen_now_ms(void)
{
#if defined(PC_SIMULATOR)
    return (uint32_t)lv_tick_get();
#else
    return (uint32_t)(esp_timer_get_time() / 1000LL);
#endif
}

static void restart_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ESP_LOGI(TAG, "Restarting OTA session");
    ota_service_stop_ota();
    (void)ota_service_start_ota();
}

static void update_ui(lv_timer_t *t)
{
    (void)t;
#if defined(PC_SIMULATOR)
    ota_service_tick(screen_now_ms());
#else
    (void)screen_now_ms();
#endif

    ota_status_t st;
    ota_service_get_status(&st);

    if (st.state == OTA_STATE_READY) {
        if (s_card_ready != NULL) lv_obj_set_hidden(s_card_ready, false);
        if (s_card_status != NULL) lv_obj_set_hidden(s_card_status, true);

        char buf[48];
        snprintf(buf, sizeof(buf), "Wi-Fi: %s", st.creds.ssid);
        set_lbl(s_lbl_ssid, s_cache_ssid, sizeof(s_cache_ssid), buf);

        snprintf(buf, sizeof(buf), "Senha: %s", st.creds.password);
        set_lbl(s_lbl_pass, s_cache_pass, sizeof(s_cache_pass), buf);

        snprintf(buf, sizeof(buf), "PIN: %s", st.creds.pin);
        set_lbl(s_lbl_pin, s_cache_pin, sizeof(s_cache_pin), buf);

        uint32_t sec = st.remaining_ms / 1000U;
        snprintf(buf, sizeof(buf),
                 s_narrow ? "http://%s\nExpira em %02u:%02u" : "http://%s   |   Expira em %02u:%02u",
                 st.creds.ip[0] != '\0' ? st.creds.ip : OTA_SOFTAP_IP,
                 (unsigned)(sec / 60U), (unsigned)(sec % 60U));
        set_lbl(s_lbl_timer, s_cache_timer, sizeof(s_cache_timer), buf);
        return;
    }

    if (s_card_ready != NULL) lv_obj_set_hidden(s_card_ready, true);
    if (s_card_status != NULL) lv_obj_set_hidden(s_card_status, false);

    if (st.state == OTA_STATE_UPLOADING) {
        if (s_bar != NULL) {
            lv_obj_set_hidden(s_bar, false);
            lv_bar_set_value(s_bar, st.progress_pct, LV_ANIM_OFF);
        }
        if (s_lbl_prog != NULL) lv_obj_set_hidden(s_lbl_prog, false);
        if (s_btn_restart != NULL) lv_obj_set_hidden(s_btn_restart, true);
        if (s_lbl_status != NULL) lv_obj_set_style_text_color(s_lbl_status, lv_color_make(255, 160, 0), 0);
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), "Gravando firmware... Nao desligue!");

        char pbuf[48];
        snprintf(pbuf, sizeof(pbuf), "%u%% (%u / %u KB)",
                 (unsigned)st.progress_pct,
                 (unsigned)(st.bytes_written / 1024U),
                 (unsigned)(st.total_bytes / 1024U));
        set_lbl(s_lbl_prog, s_cache_prog, sizeof(s_cache_prog), pbuf);
    } else if (st.state == OTA_STATE_SUCCESS) {
        if (s_bar != NULL) {
            lv_obj_set_hidden(s_bar, false);
            lv_bar_set_value(s_bar, 100, LV_ANIM_OFF);
        }
        if (s_lbl_prog != NULL) lv_obj_set_hidden(s_lbl_prog, true);
        if (s_btn_restart != NULL) lv_obj_set_hidden(s_btn_restart, true);
        if (s_lbl_status != NULL) lv_obj_set_style_text_color(s_lbl_status, lv_color_make(0, 168, 89), 0);
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), "Concluido! Reiniciando...");
    } else {
        if (s_bar != NULL) lv_obj_set_hidden(s_bar, true);
        if (s_lbl_prog != NULL) lv_obj_set_hidden(s_lbl_prog, true);
        if (s_btn_restart != NULL) lv_obj_set_hidden(s_btn_restart, false);
        if (s_lbl_status != NULL) {
            lv_color_t col = (st.state == OTA_STATE_EXPIRED)
                                 ? lv_color_make(255, 200, 0)
                                 : lv_color_make(230, 60, 60);
            lv_obj_set_style_text_color(s_lbl_status, col, 0);
        }
        const char *msg = st.message[0] != '\0' ? st.message : "Sessao OTA encerrada";
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), msg);
    }
}

void ota_screen_init(lv_obj_t *parent)
{
    if (parent == NULL) {
        return;
    }
    ota_screen_deinit();

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    s_narrow = (dw < 240);
    int32_t card_w = s_narrow ? (dw - 12) : 304;
    int32_t card_h = s_narrow ? (body_h - 20) : (body_h - 14);
    int32_t lbl_w = card_w - 16;

    s_cache_ssid[0] = s_cache_pass[0] = s_cache_pin[0] = '\0';
    s_cache_timer[0] = s_cache_status[0] = s_cache_prog[0] = '\0';

    /* Card READY (credenciais SoftAP + PIN) */
    s_card_ready = lv_obj_create(parent);
    lv_obj_set_size(s_card_ready, card_w, card_h);
    lv_obj_align(s_card_ready, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_card_ready, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(s_card_ready, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(s_card_ready, 1, 0);
    lv_obj_set_style_radius(s_card_ready, 8, 0);
    lv_obj_set_style_pad_all(s_card_ready, 8, 0);
    lv_obj_set_scrollable(s_card_ready, false);
    lv_obj_set_flex_flow(s_card_ready, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_card_ready, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_card_ready, s_narrow ? 10 : 5, 0);

    s_lbl_ssid = lv_label_create(s_card_ready);
    lv_obj_set_width(s_lbl_ssid, lbl_w);
    lv_obj_set_style_text_align(s_lbl_ssid, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_ssid, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_ssid, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_ssid, lv_color_make(240, 240, 240), 0);

    s_lbl_pass = lv_label_create(s_card_ready);
    lv_obj_set_width(s_lbl_pass, lbl_w);
    lv_obj_set_style_text_align(s_lbl_pass, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_pass, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_pass, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_pass, lv_color_make(180, 190, 220), 0);

    s_lbl_pin = lv_label_create(s_card_ready);
    lv_obj_set_width(s_lbl_pin, lbl_w);
    lv_obj_set_style_text_align(s_lbl_pin, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_pin, &ui_font_16, 0);
    lv_obj_set_style_text_color(s_lbl_pin, lv_color_make(0, 168, 89), 0);

    s_lbl_url = lv_label_create(s_card_ready);
    lv_label_set_text(s_lbl_url,
                      s_narrow ? "Abra o navegador ou use\n.\\tools\\ota.ps1"
                               : "Abra o navegador ou use .\\tools\\ota.ps1");
    lv_obj_set_width(s_lbl_url, lbl_w);
    lv_obj_set_style_text_align(s_lbl_url, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_url, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_url, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_lbl_url, lv_color_make(150, 160, 185), 0);

    s_lbl_timer = lv_label_create(s_card_ready);
    lv_obj_set_width(s_lbl_timer, lbl_w);
    lv_obj_set_style_text_align(s_lbl_timer, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_timer, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_timer, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_lbl_timer, lv_color_make(255, 200, 0), 0);

    /* Card STATUS (uploading / success / error / locked / expired) */
    s_card_status = lv_obj_create(parent);
    lv_obj_set_size(s_card_status, card_w, card_h);
    lv_obj_align(s_card_status, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_card_status, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(s_card_status, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(s_card_status, 1, 0);
    lv_obj_set_style_radius(s_card_status, 8, 0);
    lv_obj_set_style_pad_all(s_card_status, 10, 0);
    lv_obj_set_scrollable(s_card_status, false);
    lv_obj_set_flex_flow(s_card_status, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_card_status, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_card_status, 10, 0);
    lv_obj_set_hidden(s_card_status, true);

    s_lbl_status = lv_label_create(s_card_status);
    lv_obj_set_style_text_font(s_lbl_status, s_narrow ? &ui_font_12 : &ui_font_14, 0);
    lv_obj_set_width(s_lbl_status, s_narrow ? (card_w - 20) : 276);
    lv_label_set_long_mode(s_lbl_status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_lbl_status, LV_TEXT_ALIGN_CENTER, 0);

    s_bar = lv_bar_create(s_card_status);
    lv_obj_set_size(s_bar, s_narrow ? (dw - 36) : 250, 14);
    lv_bar_set_range(s_bar, 0, 100);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_bar, lv_color_make(35, 35, 48), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_bar, lv_color_make(0, 168, 89), LV_PART_INDICATOR);

    s_lbl_prog = lv_label_create(s_card_status);
    lv_obj_set_style_text_font(s_lbl_prog, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_prog, lv_color_make(180, 190, 220), 0);

    s_btn_restart = lv_button_create(s_card_status);
    lv_obj_set_size(s_btn_restart, s_narrow ? (dw - 32) : 170, 32);
    lv_obj_set_style_bg_color(s_btn_restart, lv_color_make(0, 86, 165), 0);
    lv_obj_set_style_radius(s_btn_restart, 6, 0);
    lv_obj_add_event_cb(s_btn_restart, restart_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *r_lbl = lv_label_create(s_btn_restart);
    lv_label_set_text(r_lbl, "Reiniciar Sessao");
    lv_obj_set_style_text_font(r_lbl, &ui_font_12, 0);
    lv_obj_center(r_lbl);

    (void)ota_service_start_ota();
    update_ui(NULL);
    s_timer = lv_timer_create(update_ui, 250, NULL);
}

void ota_screen_deinit(void)
{
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    if (!ota_service_is_busy()) {
        ota_service_stop_ota();
    }
    s_card_ready = NULL;
    s_lbl_ssid = NULL;
    s_lbl_pass = NULL;
    s_lbl_url = NULL;
    s_lbl_pin = NULL;
    s_lbl_timer = NULL;
    s_card_status = NULL;
    s_lbl_status = NULL;
    s_bar = NULL;
    s_lbl_prog = NULL;
    s_btn_restart = NULL;
}

#else
void ota_screen_init(lv_obj_t *parent) { (void)parent; }
void ota_screen_deinit(void) {}
#endif
