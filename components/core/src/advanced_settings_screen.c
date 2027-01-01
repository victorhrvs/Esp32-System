#include "advanced_settings_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "storage_service.h"
#include "sd_log_service.h"

#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lvgl_port.h"
static const char *TAG = "adv_settings";
#endif

#ifndef HOST_TESTING

static advanced_settings_callbacks_t s_cbs = {0};
static lv_obj_t *s_status_lbl = NULL;

static void ota_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_ota != NULL) {
        s_cbs.on_open_ota();
    }
}

static void github_ota_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_github_ota != NULL) {
        s_cbs.on_open_github_ota();
    }
}

static void wifi_logs_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_wifi_logs != NULL) {
        s_cbs.on_open_wifi_logs();
    }
}

static void sd_logs_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_sd_logs != NULL) {
        s_cbs.on_open_sd_logs();
    }
}

static void format_sd_async_done(bool ok)
{
    if (s_status_lbl != NULL) {
        lv_label_set_text(s_status_lbl, ok ? "Cartão SD formatado com sucesso." : "Falha ao formatar SD.");
        lv_obj_set_style_text_color(s_status_lbl,
                                    ok ? lv_color_make(0, 168, 89) : lv_color_make(230, 0, 0),
                                    0);
    }
}

#if !defined(PC_SIMULATOR)
static void format_sd_task(void *arg)
{
    (void)arg;
    sd_log_service_pause_for_format();
    bool ok = storage_service_sdcard_format();
    sd_log_service_resume_after_format();
    if (lvgl_port_lock(500)) {
        format_sd_async_done(ok);
        lvgl_port_unlock();
    }
    vTaskDelete(NULL);
}
#endif

static void on_format_confirmed(bool confirmed, void *user_data)
{
    (void)user_data;
    if (!confirmed) {
        return;
    }
    if (s_status_lbl != NULL) {
        lv_label_set_text(s_status_lbl, "Formatando cartão SD...");
        lv_obj_set_style_text_color(s_status_lbl, lv_color_make(255, 200, 0), 0);
    }
#if !defined(PC_SIMULATOR)
    if (xTaskCreate(format_sd_task, "sd_fmt_task", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed creating sd_fmt_task");
        format_sd_async_done(false);
    }
#else
    format_sd_async_done(storage_service_sdcard_format());
#endif
}

static void format_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ui_confirm_opts_t opts = {
        .title = "Formatar SD",
        .message = "Apagar todos os dados do cartão SD?",
        .confirm_label = "Formatar",
        .cancel_label = "Cancelar",
        .destructive = true,
    };
    (void)shell_ui_show_confirm(&opts, on_format_confirmed, NULL);
}

static void style_adv_btn(lv_obj_t *btn, bool narrow)
{
    if (narrow) {
        lv_obj_set_style_pad_hor(btn, 6, 0);
        lv_obj_set_style_text_font(btn, &ui_font_10, 0);
    }
}

void advanced_settings_screen_init(lv_obj_t *parent, const advanced_settings_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    advanced_settings_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (advanced_settings_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    bool narrow = (dw < 240);

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 28);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    lv_obj_t *btn_ota = ui_flex_list_add_button(list, LV_SYMBOL_UPLOAD, "Atualização OTA");
    style_adv_btn(btn_ota, narrow);
    lv_obj_add_event_cb(btn_ota, ota_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_gh_ota = ui_flex_list_add_button(list, LV_SYMBOL_DOWNLOAD,
                                                   narrow ? "OTA via GitHub" : "Atualizar via GitHub");
    style_adv_btn(btn_gh_ota, narrow);
    lv_obj_add_event_cb(btn_gh_ota, github_ota_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_logs = ui_flex_list_add_button(list, LV_SYMBOL_WIFI, "Logs Wi-Fi");
    style_adv_btn(btn_logs, narrow);
    lv_obj_add_event_cb(btn_logs, wifi_logs_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_sd_logs = ui_flex_list_add_button(list, LV_SYMBOL_SD_CARD, "Logs no SD");
    style_adv_btn(btn_sd_logs, narrow);
    lv_obj_add_event_cb(btn_sd_logs, sd_logs_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_fmt = ui_flex_list_add_button(list, LV_SYMBOL_TRASH,
                                                narrow ? "Formatar SD" : "Formatar Cartão SD");
    style_adv_btn(btn_fmt, narrow);
    lv_obj_set_style_border_color(btn_fmt, lv_color_make(140, 40, 40), 0);
    lv_obj_add_event_cb(btn_fmt, format_btn_cb, LV_EVENT_CLICKED, NULL);

    s_status_lbl = lv_label_create(parent);
    lv_label_set_text(s_status_lbl, "");
    lv_obj_set_width(s_status_lbl, dw - 12);
    lv_obj_set_style_text_align(s_status_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_status_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(s_status_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
}

void advanced_settings_screen_deinit(void)
{
    shell_ui_close_confirm();
    s_status_lbl = NULL;
}

#else
void advanced_settings_screen_init(lv_obj_t *parent, const advanced_settings_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void advanced_settings_screen_deinit(void) {}
#endif
