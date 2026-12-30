#include "wifi_log_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ota_service.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ui_fonts.h"

static const char *TAG = "wifi_log_screen";

#ifndef HOST_TESTING

static lv_timer_t *s_timer = NULL;
static lv_obj_t *s_lbl_ssid = NULL;
static lv_obj_t *s_lbl_pass = NULL;
static lv_obj_t *s_lbl_pin = NULL;
static lv_obj_t *s_lbl_status = NULL;
static lv_obj_t *s_btn_action = NULL;
static lv_obj_t *s_lbl_btn = NULL;

static char s_cache_ssid[48] = {0};
static char s_cache_pass[48] = {0};
static char s_cache_pin[32] = {0};
static char s_cache_status[64] = {0};
static char s_cache_btn[32] = {0};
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

static void action_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (ota_service_is_log_active()) {
        ESP_LOGI(TAG, "User stopped Wi-Fi log session");
        ota_service_stop_log_session();
    } else {
        ESP_LOGI(TAG, "User started Wi-Fi log session");
        (void)ota_service_start_log_session();
    }
}

static void update_ui(lv_timer_t *t)
{
    (void)t;
#if defined(PC_SIMULATOR)
    ota_service_tick((uint32_t)lv_tick_get());
#endif

    ota_status_t st;
    ota_service_get_status(&st);

    if (ota_service_is_log_active()) {
        char buf[48];
        snprintf(buf, sizeof(buf), "Wi-Fi: %s", st.creds.ssid);
        set_lbl(s_lbl_ssid, s_cache_ssid, sizeof(s_cache_ssid), buf);

        snprintf(buf, sizeof(buf), "Senha: %s", st.creds.password);
        set_lbl(s_lbl_pass, s_cache_pass, sizeof(s_cache_pass), buf);

        snprintf(buf, sizeof(buf),
                 s_narrow ? "PIN: %s\nhttp://%s" : "PIN: %s   (http://%s)",
                 st.creds.pin, st.creds.ip[0] != '\0' ? st.creds.ip : OTA_SOFTAP_IP);
        set_lbl(s_lbl_pin, s_cache_pin, sizeof(s_cache_pin), buf);

        if (st.log_client_seen) {
            lv_obj_set_style_text_color(s_lbl_status, lv_color_make(0, 168, 89), 0);
            set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), "Transmitindo logs (ativo em 2o plano)");
        } else {
            uint32_t sec = st.remaining_ms / 1000U;
            char sbuf[64];
            snprintf(sbuf, sizeof(sbuf), "Aguardando PC... (%02u:%02u)",
                     (unsigned)(sec / 60U), (unsigned)(sec % 60U));
            lv_obj_set_style_text_color(s_lbl_status, lv_color_make(255, 200, 0), 0);
            set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), sbuf);
        }

        if (s_btn_action != NULL) {
            lv_obj_set_style_bg_color(s_btn_action, lv_color_make(190, 30, 30), 0);
        }
        set_lbl(s_lbl_btn, s_cache_btn, sizeof(s_cache_btn), "Encerrar Logs Wi-Fi");
    } else {
        set_lbl(s_lbl_ssid, s_cache_ssid, sizeof(s_cache_ssid), "Logs Wi-Fi inativos");
        set_lbl(s_lbl_pass, s_cache_pass, sizeof(s_cache_pass), "");
        set_lbl(s_lbl_pin, s_cache_pin, sizeof(s_cache_pin), "");
        const char *msg = st.message[0] != '\0' ? st.message : "Sessao encerrada";
        lv_obj_set_style_text_color(s_lbl_status, lv_color_make(180, 190, 220), 0);
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), msg);
        if (s_btn_action != NULL) {
            lv_obj_set_style_bg_color(s_btn_action, lv_color_make(0, 86, 165), 0);
        }
        set_lbl(s_lbl_btn, s_cache_btn, sizeof(s_cache_btn), "Iniciar Logs Wi-Fi");
    }
}

void wifi_log_screen_init(lv_obj_t *parent)
{
    if (parent == NULL) {
        return;
    }
    wifi_log_screen_deinit();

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
    s_cache_status[0] = s_cache_btn[0] = '\0';

    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, card_w, card_h);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(card, s_narrow ? 10 : 5, 0);

    s_lbl_ssid = lv_label_create(card);
    lv_obj_set_width(s_lbl_ssid, lbl_w);
    lv_obj_set_style_text_align(s_lbl_ssid, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_ssid, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_ssid, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_ssid, lv_color_make(240, 240, 240), 0);

    s_lbl_pass = lv_label_create(card);
    lv_obj_set_width(s_lbl_pass, lbl_w);
    lv_obj_set_style_text_align(s_lbl_pass, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_pass, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_pass, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_pass, lv_color_make(180, 190, 220), 0);

    s_lbl_pin = lv_label_create(card);
    lv_obj_set_width(s_lbl_pin, lbl_w);
    lv_obj_set_style_text_align(s_lbl_pin, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_pin, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_pin, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_pin, lv_color_make(0, 168, 89), 0);

    s_lbl_status = lv_label_create(card);
    lv_obj_set_width(s_lbl_status, lbl_w);
    lv_obj_set_style_text_align(s_lbl_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_status, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_lbl_status, lv_color_make(255, 200, 0), 0);

    s_btn_action = lv_button_create(card);
    lv_obj_set_size(s_btn_action, s_narrow ? (dw - 32) : 190, 30);
    lv_obj_set_style_bg_color(s_btn_action, lv_color_make(190, 30, 30), 0);
    lv_obj_set_style_radius(s_btn_action, 6, 0);
    lv_obj_add_event_cb(s_btn_action, action_btn_cb, LV_EVENT_CLICKED, NULL);

    s_lbl_btn = lv_label_create(s_btn_action);
    lv_obj_set_style_text_font(s_lbl_btn, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_center(s_lbl_btn);

    if (!ota_service_is_log_active()) {
        (void)ota_service_start_log_session();
    }

    update_ui(NULL);
    s_timer = lv_timer_create(update_ui, 300, NULL);
}

void wifi_log_screen_deinit(void)
{
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    /* Nao encerra a sessao de logs ao sair da tela para manter streaming em 2o plano */
    s_lbl_ssid = NULL;
    s_lbl_pass = NULL;
    s_lbl_pin = NULL;
    s_lbl_status = NULL;
    s_btn_action = NULL;
    s_lbl_btn = NULL;
}

#else
void wifi_log_screen_init(lv_obj_t *parent) { (void)parent; }
void wifi_log_screen_deinit(void) {}
#endif
