#include "app_trackpad.h"
#include "trackpad_screens.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "app_trackpad";

static app_trackpad_ctx_t *s_ctx = NULL;

static void on_ble_state_changed(ble_hid_mouse_state_t state)
{
    if (s_ctx != NULL) {
        s_ctx->ble_state = state;
    }
}

static void on_ble_host_bonded(const uint8_t mac[6], uint8_t addr_type)
{
    (void)trackpad_storage_add_peer(mac, addr_type);
}

static bool trackpad_on_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = (app_trackpad_ctx_t *)calloc(1, sizeof(app_trackpad_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Failed to allocate app_trackpad context");
        return false;
    }

    s_ctx->api = api;
    (void)trackpad_storage_load_config(&s_ctx->cfg);
    (void)trackpad_storage_get_ble_addr(s_ctx->ble_addr);

    lv_display_t *disp = lv_display_get_default();
    int32_t init_w = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t init_h = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (init_w <= 0) init_w = 320;
    if (init_h <= 0) init_h = 172;

    trackpad_engine_cfg_t ecfg = {
        .disp_w = init_w,
        .disp_h = init_h,
        .pin_bars = s_ctx->cfg.pin_bars,
        .cursor_sens_x10 = s_ctx->cfg.cursor_sens_x10,
        .natural_scroll = s_ctx->cfg.natural_scroll,
        .edge_scroll = s_ctx->cfg.edge_scroll,
        .scroll_speed = s_ctx->cfg.scroll_speed,
    };
    trackpad_engine_init(&s_ctx->engine, &ecfg);

    ble_hid_mouse_config_t bcfg = {
        .device_name = "ESP32-S3 Trackpad",
        .on_state_changed = on_ble_state_changed,
        .on_host_bonded = on_ble_host_bonded,
    };
    memcpy(bcfg.random_addr, s_ctx->ble_addr, 6);

    if (!ble_service_hid_mouse_start(&bcfg)) {
        ESP_LOGW(TAG, "BLE HID mouse start failed; UI still runs");
        s_ctx->ble_state = BLE_HID_MOUSE_OFF;
    } else {
        s_ctx->ble_state = ble_service_hid_mouse_get_state();
    }

    if (api != NULL && api->set_display_orientation != NULL &&
        s_ctx->cfg.orientation != APP_ORIENTATION_SYSTEM) {
        api->set_display_orientation(s_ctx->cfg.orientation);
    }

    ESP_LOGI(TAG, "app_trackpad started (orient=%d pin=%d sens=%u.%u)",
             (int)s_ctx->cfg.orientation,
             s_ctx->cfg.pin_bars ? 1 : 0,
             (unsigned)(s_ctx->cfg.cursor_sens_x10 / 10U),
             (unsigned)(s_ctx->cfg.cursor_sens_x10 % 10U));
    return true;
}

static void trackpad_on_stop(void)
{
    if (s_ctx == NULL) {
        return;
    }
    trackpad_settings_destroy(s_ctx);
    trackpad_screen_destroy(s_ctx);
    ble_service_hid_mouse_stop();
    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_trackpad stopped");
}

static void trackpad_on_create_page(uint8_t page_index, lv_obj_t *parent)
{
    if (s_ctx == NULL || page_index != 0) {
        return;
    }
    trackpad_screen_create(s_ctx, parent);
}

static void trackpad_on_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL || page_index != 0) {
        return;
    }
    trackpad_screen_destroy(s_ctx);
}

static void trackpad_on_open_settings(lv_obj_t *parent)
{
    if (s_ctx == NULL) {
        return;
    }
    trackpad_settings_create(s_ctx, parent);
}

static void trackpad_on_close_settings(void)
{
    if (s_ctx == NULL) {
        return;
    }
    trackpad_settings_destroy(s_ctx);
}

static void trackpad_on_orientation_changed(int32_t disp_w, int32_t disp_h)
{
    if (s_ctx == NULL) {
        return;
    }
    trackpad_screen_relayout(s_ctx, disp_w, disp_h);
}

static bool trackpad_wants_keep_screen_on(void)
{
    /* Desliga normalmente por inatividade; acordar ao tocar mantem BLE ativo */
    return false;
}

static const app_desc_t s_trackpad_desc = {
    .id = "app_trackpad",
    .name = "Trackpad",
    .subtitle = "Mouse HID",
    .icon_symbol = LV_SYMBOL_BLUETOOTH,
    .accent_color_hex = 0x0A84FF,
    .page_count = 1,
    .capture_touch_gestures = true,
    .on_start = trackpad_on_start,
    .on_stop = trackpad_on_stop,
    .on_create_page = trackpad_on_create_page,
    .on_destroy_page = trackpad_on_destroy_page,
    .on_open_settings = trackpad_on_open_settings,
    .on_close_settings = trackpad_on_close_settings,
    .on_orientation_changed = trackpad_on_orientation_changed,
    .wants_keep_screen_on = trackpad_wants_keep_screen_on,
    .on_periodic_tick = NULL,
    .on_hid_event = NULL,
};

const app_desc_t *app_trackpad_get_desc(void)
{
    return &s_trackpad_desc;
}

bool app_trackpad_is_running(void)
{
    return (s_ctx != NULL);
}

bool app_trackpad_get_settings_list_size(int32_t *out_w, int32_t *out_h)
{
    if (s_ctx == NULL || s_ctx->settings_list == NULL) {
        return false;
    }
    lv_obj_update_layout(s_ctx->settings_list);
    if (out_w != NULL) {
        *out_w = lv_obj_get_width(s_ctx->settings_list);
    }
    if (out_h != NULL) {
        *out_h = lv_obj_get_height(s_ctx->settings_list);
    }
    return true;
}
