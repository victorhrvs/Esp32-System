#include "sd_log_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "sd_log_service.h"
#include "ota_service.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "sd_log_screen";

#ifndef HOST_TESTING

static lv_timer_t *s_timer = NULL;
static lv_obj_t *s_sw_enable = NULL;
static lv_obj_t *s_lbl_status = NULL;
static lv_obj_t *s_lbl_wifi_info = NULL;
static lv_obj_t *s_btn_wifi = NULL;
static lv_obj_t *s_lbl_btn_wifi = NULL;
static lv_obj_t *s_btn_clear = NULL;
static lv_obj_t *s_btn_rot_pass = NULL;

static char s_cache_status[96] = {0};
static char s_cache_wifi[192] = {0};
static char s_cache_btn_wifi[32] = {0};
static bool s_narrow = false;
static bool s_syncing_switch = false;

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

static void update_ui(lv_timer_t *t)
{
    (void)t;
#if defined(PC_SIMULATOR)
    ota_service_tick((uint32_t)lv_tick_get());
#endif

    sd_log_status_t sd_st;
    sd_log_service_get_status(&sd_st);

    if (s_sw_enable != NULL) {
        bool is_chk = lv_obj_has_state(s_sw_enable, LV_STATE_CHECKED);
        if (is_chk != sd_st.enabled) {
            s_syncing_switch = true;
            if (sd_st.enabled) {
                lv_obj_add_state(s_sw_enable, LV_STATE_CHECKED);
            } else {
                lv_obj_remove_state(s_sw_enable, LV_STATE_CHECKED);
            }
            s_syncing_switch = false;
        }
    }

    char sbuf[96];
    float kb = (float)sd_st.total_bytes / 1024.0f;
    if (!sd_st.sd_mounted) {
        snprintf(sbuf, sizeof(sbuf), "Cartão SD ausente");
        if (s_lbl_status != NULL) {
            lv_obj_set_style_text_color(s_lbl_status, lv_color_make(230, 80, 80), 0);
        }
    } else if (sd_st.enabled) {
        if (sd_st.dropped_bytes > 0U) {
            snprintf(sbuf, sizeof(sbuf), "Gravando: %u arq (%.1f KB) | Drops %uB",
                     (unsigned)sd_st.file_count, (double)kb, (unsigned)sd_st.dropped_bytes);
            if (s_lbl_status != NULL) {
                lv_obj_set_style_text_color(s_lbl_status, lv_color_make(255, 200, 0), 0);
            }
        } else {
            snprintf(sbuf, sizeof(sbuf), "Gravando: %u arq (%.1f KB)",
                     (unsigned)sd_st.file_count, (double)kb);
            if (s_lbl_status != NULL) {
                lv_obj_set_style_text_color(s_lbl_status, lv_color_make(0, 184, 101), 0);
            }
        }
    } else {
        snprintf(sbuf, sizeof(sbuf), "Desativado (%u arq, %.1f KB)",
                 (unsigned)sd_st.file_count, (double)kb);
        if (s_lbl_status != NULL) {
            lv_obj_set_style_text_color(s_lbl_status, lv_color_make(180, 190, 220), 0);
        }
    }
    set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), sbuf);

    ota_status_t ota_st;
    ota_service_get_status(&ota_st);
    bool wifi_on = ota_service_is_sd_log_session_active();
    if (wifi_on) {
        uint32_t sec = ota_st.remaining_ms / 1000U;
        char wbuf[192];
        if (s_narrow) {
            snprintf(wbuf, sizeof(wbuf),
                     "Wi-Fi: %s\nSenha: %s\nPIN: %s (%02u:%02u)\nhttp://%s/sdlogs",
                     ota_st.creds.ssid, ota_st.creds.password, ota_st.creds.pin,
                     (unsigned)(sec / 60U), (unsigned)(sec % 60U),
                     ota_st.creds.ip[0] != '\0' ? ota_st.creds.ip : OTA_SOFTAP_IP);
        } else {
            snprintf(wbuf, sizeof(wbuf),
                     "Wi-Fi: %s  |  Senha: %s\nPIN: %s (app Android)  |  %02u:%02u\nhttp://%s/sdlogs",
                     ota_st.creds.ssid, ota_st.creds.password, ota_st.creds.pin,
                     (unsigned)(sec / 60U), (unsigned)(sec % 60U),
                     ota_st.creds.ip[0] != '\0' ? ota_st.creds.ip : OTA_SOFTAP_IP);
        }
        if (s_lbl_wifi_info != NULL) {
            lv_obj_set_hidden(s_lbl_wifi_info, false);
            lv_obj_set_style_text_color(s_lbl_wifi_info, lv_color_make(240, 244, 255), 0);
        }
        set_lbl(s_lbl_wifi_info, s_cache_wifi, sizeof(s_cache_wifi), wbuf);
        if (s_btn_wifi != NULL) {
            lv_obj_set_style_bg_color(s_btn_wifi, lv_color_make(190, 30, 30), 0);
        }
        set_lbl(s_lbl_btn_wifi, s_cache_btn_wifi, sizeof(s_cache_btn_wifi), "Encerrar Wi-Fi");
    } else {
        if (s_lbl_wifi_info != NULL) {
            if (ota_st.message[0] != '\0' &&
                (ota_st.state == OTA_STATE_ERROR || ota_st.state == OTA_STATE_EXPIRED ||
                 ota_st.state == OTA_STATE_LOCKED)) {
                lv_obj_set_hidden(s_lbl_wifi_info, false);
                lv_obj_set_style_text_color(s_lbl_wifi_info, lv_color_make(255, 180, 60), 0);
                set_lbl(s_lbl_wifi_info, s_cache_wifi, sizeof(s_cache_wifi), ota_st.message);
            } else {
                lv_obj_set_hidden(s_lbl_wifi_info, true);
                s_cache_wifi[0] = '\0';
            }
        }
        if (s_btn_wifi != NULL) {
            lv_obj_set_style_bg_color(s_btn_wifi, lv_color_make(0, 86, 165), 0);
        }
        set_lbl(s_lbl_btn_wifi, s_cache_btn_wifi, sizeof(s_cache_btn_wifi), "Baixar via Wi-Fi");
    }
}

static void enable_sw_cb(lv_event_t *e)
{
    if (s_syncing_switch || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    lv_obj_t *sw = lv_event_get_target(e);
    bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
    ESP_LOGI(TAG, "User toggled SD logging -> %d", (int)en);
    (void)sd_log_service_set_enabled(en);
    update_ui(NULL);
}

static void wifi_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (ota_service_is_sd_log_session_active()) {
        ESP_LOGI(TAG, "User stopped SD log Wi-Fi session");
        ota_service_stop_sd_log_session();
    } else {
        ESP_LOGI(TAG, "User started SD log Wi-Fi session");
        sd_log_service_flush_now(500);
        (void)ota_service_start_sd_log_session();
    }
    update_ui(NULL);
}

static void on_clear_confirmed(bool confirmed, void *user_data)
{
    (void)user_data;
    if (!confirmed) {
        return;
    }
    int deleted = sd_log_service_clear_all();
    ESP_LOGI(TAG, "User cleared SD logs (deleted=%d)", deleted);
    if (deleted < 0 && s_lbl_status != NULL) {
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), "Download em andamento!");
        lv_obj_set_style_text_color(s_lbl_status, lv_color_make(255, 200, 0), 0);
        return;
    }
    update_ui(NULL);
}

static void clear_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ui_confirm_opts_t opts = {
        .title = "Limpar logs",
        .message = "Apagar todos os logs em /sdcard/logs?",
        .confirm_label = "Apagar",
        .cancel_label = "Cancelar",
        .destructive = true,
    };
    (void)shell_ui_show_confirm(&opts, on_clear_confirmed, NULL);
}

static void on_rotate_pass_confirmed(bool confirmed, void *user_data)
{
    (void)user_data;
    if (!confirmed) {
        return;
    }
    char np[16] = {0};
    bool ok = ota_service_rotate_softap_password(np, sizeof(np));
    ESP_LOGI(TAG, "SoftAP password rotation ok=%d", (int)ok);
    if (ok && s_lbl_status != NULL) {
        set_lbl(s_lbl_status, s_cache_status, sizeof(s_cache_status), "Nova senha Wi-Fi salva!");
        lv_obj_set_style_text_color(s_lbl_status, lv_color_make(0, 184, 101), 0);
    }
    update_ui(NULL);
}

static void rotate_pass_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ui_confirm_opts_t opts = {
        .title = "Trocar senha",
        .message = "Gerar nova senha fixa do Wi-Fi SoftAP?",
        .confirm_label = "Trocar",
        .cancel_label = "Cancelar",
        .destructive = false,
    };
    (void)shell_ui_show_confirm(&opts, on_rotate_pass_confirmed, NULL);
}

static void style_btn(lv_obj_t *btn, bool narrow)
{
    if (narrow) {
        lv_obj_set_style_pad_hor(btn, 6, 0);
        lv_obj_set_style_text_font(btn, &ui_font_10, 0);
    }
}

void sd_log_screen_init(lv_obj_t *parent)
{
    if (parent == NULL) {
        return;
    }
    sd_log_screen_deinit();

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    s_narrow = (dw < 240);

    s_cache_status[0] = '\0';
    s_cache_wifi[0] = '\0';
    s_cache_btn_wifi[0] = '\0';

    const ui_theme_t *th = ui_theme_get_active();
    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, s_narrow ? (dw - 8) : 304, body_h - 8);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_hex(th->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(th->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    s_sw_enable = ui_flex_list_add_switch(list, s_narrow ? "Gravar no SD" : "Gravar logs no SD",
                                          sd_log_service_is_enabled(), enable_sw_cb, NULL);

    s_lbl_status = lv_label_create(list);
    lv_obj_set_width(s_lbl_status, LV_PCT(100));
    lv_obj_set_style_pad_hor(s_lbl_status, 6, 0);
    lv_obj_set_style_pad_ver(s_lbl_status, 2, 0);
    lv_obj_set_style_text_align(s_lbl_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_status, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_label_set_text(s_lbl_status, "");

    s_lbl_wifi_info = lv_label_create(list);
    lv_obj_set_width(s_lbl_wifi_info, LV_PCT(100));
    lv_obj_set_style_pad_all(s_lbl_wifi_info, 6, 0);
    lv_obj_set_style_bg_color(s_lbl_wifi_info, lv_color_hex(th->item_bg), 0);
    lv_obj_set_style_bg_opa(s_lbl_wifi_info, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_lbl_wifi_info, 6, 0);
    lv_obj_set_style_text_align(s_lbl_wifi_info, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lbl_wifi_info, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_lbl_wifi_info, &ui_font_10, 0);
    lv_obj_set_hidden(s_lbl_wifi_info, true);
    lv_label_set_text(s_lbl_wifi_info, "");

    s_btn_wifi = ui_flex_list_add_button(list, LV_SYMBOL_WIFI, "Baixar via Wi-Fi");
    style_btn(s_btn_wifi, s_narrow);
    lv_obj_set_style_bg_color(s_btn_wifi, lv_color_make(0, 86, 165), 0);
    lv_obj_set_style_text_color(s_btn_wifi, lv_color_white(), 0);
    lv_obj_add_event_cb(s_btn_wifi, wifi_btn_cb, LV_EVENT_CLICKED, NULL);
    /* Pega o label interno para atualizar texto sem recriar botao */
    uint32_t child_cnt = lv_obj_get_child_count(s_btn_wifi);
    if (child_cnt > 0U) {
        s_lbl_btn_wifi = lv_obj_get_child(s_btn_wifi, child_cnt - 1U);
    }

    s_btn_rot_pass = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH,
                                             s_narrow ? "Trocar senha" : "Trocar senha Wi-Fi");
    style_btn(s_btn_rot_pass, s_narrow);
    lv_obj_add_event_cb(s_btn_rot_pass, rotate_pass_btn_cb, LV_EVENT_CLICKED, NULL);

    s_btn_clear = ui_flex_list_add_button(list, LV_SYMBOL_TRASH,
                                          s_narrow ? "Limpar logs" : "Limpar logs do SD");
    style_btn(s_btn_clear, s_narrow);
    lv_obj_set_style_border_color(s_btn_clear, lv_color_make(140, 40, 40), 0);
    lv_obj_add_event_cb(s_btn_clear, clear_btn_cb, LV_EVENT_CLICKED, NULL);

    update_ui(NULL);
    s_timer = lv_timer_create(update_ui, 1000, NULL);
}

void sd_log_screen_deinit(void)
{
    shell_ui_close_confirm();
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    s_sw_enable = NULL;
    s_lbl_status = NULL;
    s_lbl_wifi_info = NULL;
    s_btn_wifi = NULL;
    s_lbl_btn_wifi = NULL;
    s_btn_clear = NULL;
    s_btn_rot_pass = NULL;
}

#else
void sd_log_screen_init(lv_obj_t *parent) { (void)parent; }
void sd_log_screen_deinit(void) {}
#endif
