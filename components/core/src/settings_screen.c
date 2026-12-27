#include "settings_screen.h"
#include "ui_flex_list.h"
#include "storage_service.h"
#include "ble_service.h"
#include "phone_sync.h"

#include <stdio.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lvgl_port.h"
#endif

static const char *TAG = "settings_screen";

#ifndef HOST_TESTING

static settings_screen_callbacks_t s_cbs = {0};
static lv_obj_t *s_rot_val_lbl = NULL;
static lv_obj_t *s_status_lbl = NULL;
static lv_obj_t *s_confirm_box = NULL;

static void update_rotation_label(void)
{
    if (s_rot_val_lbl == NULL) {
        return;
    }
    uint16_t rot = (s_cbs.get_rotation != NULL) ? s_cbs.get_rotation() : 90U;
    char buf[16];
    snprintf(buf, sizeof(buf), "%u°", (unsigned)rot);
    lv_label_set_text(s_rot_val_lbl, buf);
}

static void ble_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_ble_scan != NULL) {
        s_cbs.on_open_ble_scan();
    }
}

static void ota_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_ota != NULL) {
        s_cbs.on_open_ota();
    }
}

static void wifi_logs_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_wifi_logs != NULL) {
        s_cbs.on_open_wifi_logs();
    }
}

static void hid_autorec_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        (void)ble_service_set_auto_reconnect(en);
        ESP_LOGI(TAG, "HID auto-reconnect -> %s", en ? "ON" : "OFF");
    }
}

static void phone_sync_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        (void)phone_sync_set_boot_enabled(en);
        ESP_LOGI(TAG, "Android sync boot -> %s", en ? "ON" : "OFF");
    }
}

static void rot_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_cbs.on_toggle_rotation != NULL) {
        uint16_t next = s_cbs.on_toggle_rotation();
        ESP_LOGI(TAG, "Display rotated to %u deg", (unsigned)next);
    }
    update_rotation_label();
}

static void format_sd_async_done(bool ok)
{
    if (s_status_lbl != NULL) {
        lv_label_set_text(s_status_lbl, ok ? "Cartao SD formatado com sucesso." : "Falha ao formatar SD.");
        lv_obj_set_style_text_color(s_status_lbl,
                                    ok ? lv_color_make(0, 168, 89) : lv_color_make(230, 0, 0),
                                    0);
    }
}

#if !defined(PC_SIMULATOR)
static void format_sd_task(void *arg)
{
    (void)arg;
    bool ok = storage_service_sdcard_format();
    if (lvgl_port_lock(500)) {
        format_sd_async_done(ok);
        lvgl_port_unlock();
    }
    vTaskDelete(NULL);
}
#endif

static void confirm_yes_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_confirm_box != NULL) {
        lv_msgbox_close(s_confirm_box);
        s_confirm_box = NULL;
    }
    if (s_status_lbl != NULL) {
        lv_label_set_text(s_status_lbl, "Formatando cartao SD...");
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

static void confirm_no_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_confirm_box != NULL) {
        lv_msgbox_close(s_confirm_box);
        s_confirm_box = NULL;
    }
}

static void format_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED || s_confirm_box != NULL) {
        return;
    }

    s_confirm_box = lv_msgbox_create(NULL);
    lv_msgbox_add_title(s_confirm_box, "Formatar SD");
    lv_msgbox_add_text(s_confirm_box, "Apagar todos os dados do cartao SD?");
    lv_obj_t *btn_cancel = lv_msgbox_add_footer_button(s_confirm_box, "Cancelar");
    lv_obj_t *btn_yes = lv_msgbox_add_footer_button(s_confirm_box, "Formatar");
    lv_obj_set_style_bg_color(btn_yes, lv_color_make(190, 30, 30), 0);
    lv_obj_add_event_cb(btn_cancel, confirm_no_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(btn_yes, confirm_yes_cb, LV_EVENT_CLICKED, NULL);
}

void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    settings_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (settings_screen_callbacks_t){0};
    }

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, 304, 110);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    lv_obj_t *btn_ble = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH, "Sincronizar Bluetooth");
    lv_obj_add_event_cb(btn_ble, ble_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *row_hid = lv_obj_create(list);
    lv_obj_set_size(row_hid, lv_pct(100), 34);
    lv_obj_set_style_bg_color(row_hid, lv_color_make(35, 35, 48), 0);
    lv_obj_set_style_border_color(row_hid, lv_color_make(60, 60, 80), 0);
    lv_obj_set_style_border_width(row_hid, 1, 0);
    lv_obj_set_style_radius(row_hid, 6, 0);
    lv_obj_set_style_pad_hor(row_hid, 8, 0);
    lv_obj_set_style_pad_ver(row_hid, 2, 0);
    lv_obj_set_flex_flow(row_hid, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_hid, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row_hid, false);
    lv_obj_t *hid_lbl = lv_label_create(row_hid);
    lv_label_set_text(hid_lbl, "Auto-reconectar HID");
    lv_obj_set_style_text_font(hid_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(hid_lbl, lv_color_make(235, 238, 245), 0);
    lv_obj_t *hid_sw = lv_switch_create(row_hid);
    lv_obj_set_size(hid_sw, 38, 20);
    if (ble_service_get_auto_reconnect()) {
        lv_obj_add_state(hid_sw, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(hid_sw, hid_autorec_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *row_phone = lv_obj_create(list);
    lv_obj_set_size(row_phone, lv_pct(100), 34);
    lv_obj_set_style_bg_color(row_phone, lv_color_make(35, 35, 48), 0);
    lv_obj_set_style_border_color(row_phone, lv_color_make(60, 60, 80), 0);
    lv_obj_set_style_border_width(row_phone, 1, 0);
    lv_obj_set_style_radius(row_phone, 6, 0);
    lv_obj_set_style_pad_hor(row_phone, 8, 0);
    lv_obj_set_style_pad_ver(row_phone, 2, 0);
    lv_obj_set_flex_flow(row_phone, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_phone, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row_phone, false);
    lv_obj_t *phone_lbl = lv_label_create(row_phone);
    lv_label_set_text(phone_lbl, "Sincronizar Android");
    lv_obj_set_style_text_font(phone_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(phone_lbl, lv_color_make(235, 238, 245), 0);
    lv_obj_t *phone_sw = lv_switch_create(row_phone);
    lv_obj_set_size(phone_sw, 38, 20);
    if (phone_sync_get_boot_enabled()) {
        lv_obj_add_state(phone_sw, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(phone_sw, phone_sync_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *btn_ota = ui_flex_list_add_button(list, LV_SYMBOL_UPLOAD, "Atualizacao OTA");
    lv_obj_add_event_cb(btn_ota, ota_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_logs = ui_flex_list_add_button(list, LV_SYMBOL_WIFI, "Logs Wi-Fi");
    lv_obj_add_event_cb(btn_logs, wifi_logs_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_rot = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH, "Rotacionar Tela (90 / 270)");
    s_rot_val_lbl = lv_label_create(btn_rot);
    lv_obj_set_style_text_font(s_rot_val_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_rot_val_lbl, lv_color_make(0, 180, 255), 0);
    update_rotation_label();
    lv_obj_add_event_cb(btn_rot, rot_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_fmt = ui_flex_list_add_button(list, LV_SYMBOL_SD_CARD, "Formatar Cartao SD");
    lv_obj_set_style_border_color(btn_fmt, lv_color_make(140, 40, 40), 0);
    lv_obj_add_event_cb(btn_fmt, format_btn_cb, LV_EVENT_CLICKED, NULL);

    s_status_lbl = lv_label_create(parent);
    lv_label_set_text(s_status_lbl, "");
    lv_obj_set_style_text_font(s_status_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_MID, 0, -6);
}

void settings_screen_deinit(void)
{
    if (s_confirm_box != NULL) {
        lv_msgbox_close(s_confirm_box);
        s_confirm_box = NULL;
    }
    s_rot_val_lbl = NULL;
    s_status_lbl = NULL;
}

#else
void settings_screen_init(lv_obj_t *parent, const settings_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void settings_screen_deinit(void) {}
#endif
