#include "bt_config_screen.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"
#include "ble_service.h"
#include "ui_fonts.h"
#include "phone_sync.h"
#include "ui_fonts.h"

#include "esp_log.h"
#include "ui_fonts.h"

static const char *TAG = "bt_config_screen";

#ifndef HOST_TESTING

static bt_config_screen_callbacks_t s_cbs = {0};

static void ble_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_cbs.on_open_ble_scan != NULL) {
        s_cbs.on_open_ble_scan();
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

static void hid_autorec_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        (void)ble_service_set_auto_reconnect(en);
        ESP_LOGI(TAG, "HID auto-reconnect -> %s", en ? "ON" : "OFF");
    }
}

static lv_obj_t *add_switch_row(lv_obj_t *list, bool narrow, const char *txt,
                                bool checked, lv_event_cb_t cb)
{
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_set_size(row, lv_pct(100), narrow ? 30 : 34);
    lv_obj_set_style_bg_color(row, lv_color_make(35, 35, 48), 0);
    lv_obj_set_style_border_color(row, lv_color_make(60, 60, 80), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 6, 0);
    lv_obj_set_style_pad_hor(row, narrow ? 6 : 8, 0);
    lv_obj_set_style_pad_ver(row, 2, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);

    lv_obj_t *lbl = lv_label_create(row);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(235, 238, 245), 0);

    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, narrow ? 34 : 38, narrow ? 18 : 20);
    if (checked) {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

void bt_config_screen_init(lv_obj_t *parent, const bt_config_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    bt_config_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (bt_config_screen_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = dh - 30;
    bool narrow = (dw < 240);

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, narrow ? (body_h - 12) : 124);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    lv_obj_t *btn_ble = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH, "Buscar Bluetooth");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_ble, 6, 0);
        lv_obj_set_style_text_font(btn_ble, &ui_font_10, 0);
    }
    lv_obj_add_event_cb(btn_ble, ble_btn_cb, LV_EVENT_CLICKED, NULL);

    (void)add_switch_row(list, narrow,
                         narrow ? "Sincr. Android" : "Sincronizar Android",
                         phone_sync_get_boot_enabled(),
                         phone_sync_sw_cb);

    (void)add_switch_row(list, narrow,
                         narrow ? "Auto-recon. HID" : "Auto-reconectar HID",
                         ble_service_get_auto_reconnect(),
                         hid_autorec_sw_cb);
}

void bt_config_screen_deinit(void)
{
    s_cbs = (bt_config_screen_callbacks_t){0};
}

#else
void bt_config_screen_init(lv_obj_t *parent, const bt_config_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void bt_config_screen_deinit(void) {}
#endif
