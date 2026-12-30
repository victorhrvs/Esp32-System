#include "bt_config_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "ble_service.h"
#include "phone_sync.h"

#include "esp_log.h"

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
        lv_obj_t *sw = lv_event_get_target_obj(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        (void)phone_sync_set_boot_enabled(en);
        ESP_LOGI(TAG, "Android sync boot -> %s", en ? "ON" : "OFF");
    }
}

static void hid_autorec_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_obj_t *sw = lv_event_get_target_obj(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        (void)ble_service_set_auto_reconnect(en);
        ESP_LOGI(TAG, "HID auto-reconnect -> %s", en ? "ON" : "OFF");
    }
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
    if (dw <= 0) dw = 320;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    bool narrow = (dw < 240);

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 12);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_bg_color(list, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(list, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    lv_obj_t *btn_ble = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH, "Buscar Bluetooth");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_ble, 6, 0);
        lv_obj_set_style_text_font(btn_ble, &ui_font_10, 0);
    }
    lv_obj_add_event_cb(btn_ble, ble_btn_cb, LV_EVENT_CLICKED, NULL);

    (void)ui_flex_list_add_switch(list,
                                  narrow ? "Sincr. Android" : "Sincronizar Android",
                                  phone_sync_get_boot_enabled(),
                                  phone_sync_sw_cb,
                                  NULL);

    (void)ui_flex_list_add_switch(list,
                                  narrow ? "Auto-recon. HID" : "Auto-reconectar HID",
                                  ble_service_get_auto_reconnect(),
                                  hid_autorec_sw_cb,
                                  NULL);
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
