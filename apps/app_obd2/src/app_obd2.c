#include "app_obd2.h"
#include "obd2_config_loader.h"
#include "obd_storage.h"
#include "obd_logger.h"
#include "obd_screens.h"
#include "ble_service.h"
#include "phone_sync.h"
#include "wifi_service.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "app_obd2";

typedef struct {
    const app_runtime_api_t *api;
    bool page_alive[3];
    bool settings_alive;
    bool blink_state;
#ifndef HOST_TESTING
    lv_timer_t *ui_timer;
#endif
} app_obd2_ctx_t;

static app_obd2_ctx_t *s_ctx = NULL;

static void refresh_ui(void)
{
    if (s_ctx == NULL) return;
    obd_data_t data;
    obd_reader_get_data(&data);
    bool active = obd_reader_is_sim_mode() || obd_reader_is_connected();

    float speed_kmh = 0.0f;
    bool speed_valid = obd_reader_get_display_speed(&speed_kmh);

    uint16_t speed_limit_kmh = 0U;
    uint16_t radar_dist_m = 0U;
    (void)phone_sync_get_speed_limit_now(&speed_limit_kmh, &radar_dist_m);
    bool speed_exceeded = (speed_limit_kmh > 0U && speed_valid && isfinite(speed_kmh) &&
                           speed_kmh > (float)speed_limit_kmh + 5.0f);

    if ((active && data.coolant_temp > 102.0f) || speed_exceeded) {
        s_ctx->blink_state = !s_ctx->blink_state;
    } else {
        s_ctx->blink_state = false;
    }

    if (s_ctx->page_alive[0]) {
        obd_dash_screen_update(&data, active, speed_kmh, speed_valid,
                               speed_limit_kmh, radar_dist_m, s_ctx->blink_state);
    }
    if (s_ctx->page_alive[1]) {
        eff_snapshot_t snap;
        obd_reader_get_efficiency_snapshot(&snap);
        obd_efficiency_screen_update(&snap, speed_kmh, speed_valid);
    }
    if (s_ctx->page_alive[2]) {
        obd_speed_screen_update(&data, active, speed_kmh, speed_valid,
                                speed_limit_kmh, radar_dist_m, s_ctx->blink_state);
    }
}

static void on_goto_page_req(uint8_t page_index)
{
    if (s_ctx != NULL && s_ctx->api != NULL && s_ctx->api->goto_page != NULL) {
        s_ctx->api->goto_page(page_index);
    }
}

static void on_state_changed(void)
{
    if (s_ctx != NULL && s_ctx->page_alive[0]) {
        obd_dash_screen_update_highlight(obd_reader_get_priority());
    }
    refresh_ui();
}

#ifndef HOST_TESTING
static void ui_timer_cb(lv_timer_t *t)
{
    (void)t;
    obd_reader_tick(250);
    refresh_ui();
}
#endif

static bool obd2_on_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = (app_obd2_ctx_t *)calloc(1, sizeof(app_obd2_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Failed allocating app_obd2 context");
        return false;
    }
    s_ctx->api = api;

    uint8_t mac[6];
    obd_storage_load_mac(mac);
    float voff = obd_storage_load_voltage_offset();

    (void)phone_sync_acquire();
    (void)ble_service_acquire();
    phone_sync_register_telemetry_provider(obd_reader_format_phone_csv);

    (void)obd_logger_start(OBD2_GOOGLE_DRIVE_URL);
    (void)obd_reader_start(mac, OBD2_PASSKEY, voff);
    wifi_service_start_sntp_fallback(15000U);

#ifndef HOST_TESTING
    s_ctx->ui_timer = lv_timer_create(ui_timer_cb, 250, NULL);
#endif
    ESP_LOGI(TAG, "app_obd2 started");
    return true;
}

static void obd2_on_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL || page_index >= 3) return;
    if (page_index == 0) obd_dash_screen_destroy();
    else if (page_index == 1) obd_efficiency_screen_destroy();
    else if (page_index == 2) obd_speed_screen_destroy();
    s_ctx->page_alive[page_index] = false;
}

static void obd2_on_close_settings(void)
{
    if (s_ctx == NULL) return;
    if (s_ctx->settings_alive) {
        obd_settings_screen_destroy();
        s_ctx->settings_alive = false;
    }
}

static void obd2_on_stop(void)
{
    if (s_ctx == NULL) return;
#ifndef HOST_TESTING
    if (s_ctx->ui_timer != NULL) {
        lv_timer_del(s_ctx->ui_timer);
        s_ctx->ui_timer = NULL;
    }
#endif
    obd2_on_close_settings();
    for (uint8_t i = 0; i < 3; i++) {
        obd2_on_destroy_page(i);
    }

    wifi_service_stop_sntp_fallback();
    obd_logger_stop();
    obd_reader_stop();
    phone_sync_register_telemetry_provider(NULL);
    ble_service_release();
    phone_sync_release();

    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_obd2 stopped");
}

static void obd2_on_create_page(uint8_t page_index, lv_obj_t *parent)
{
    if (s_ctx == NULL || parent == NULL || page_index >= 3) return;
    if (page_index == 0) {
        obd_dash_screen_create(parent, on_goto_page_req, on_state_changed);
        s_ctx->page_alive[0] = true;
    } else if (page_index == 1) {
        obd_efficiency_screen_create(parent, on_goto_page_req);
        s_ctx->page_alive[1] = true;
    } else if (page_index == 2) {
        obd_speed_screen_create(parent, on_goto_page_req);
        s_ctx->page_alive[2] = true;
    }
    refresh_ui();
}

static void obd2_on_open_settings(lv_obj_t *parent)
{
    if (s_ctx == NULL || parent == NULL) return;
    obd_settings_screen_create(parent, on_state_changed);
    s_ctx->settings_alive = true;
}

static bool obd2_wants_keep_screen_on(void)
{
    if (s_ctx == NULL) return false;
    return (obd_reader_get_car_state() == CAR_STATE_ON) || obd_reader_is_sim_mode();
}

static void obd2_on_periodic_tick(uint32_t dt_ms)
{
    if (s_ctx == NULL) return;
    obd_reader_tick(dt_ms);
}

static bool obd2_on_hid_event(const hid_event_t *ev)
{
    if (s_ctx == NULL || ev == NULL || !ev->pressed) {
        return false;
    }
    if (ev->action == HID_ACTION_ACTION_A) {
        on_goto_page_req(1); /* Atalho Eficiencia */
        return true;
    }
    if (ev->action == HID_ACTION_ACTION_B) {
        obd_reader_set_priority(OBD_PRIORITY_NONE);
        on_state_changed();
        return true;
    }
    return false;
}

static const app_desc_t s_app_obd2_desc = {
    .id = "app_obd2",
    .name = "OBD2 Civic",
    .subtitle = "Civic LX - BLE",
    .icon_symbol = LV_SYMBOL_CHARGE,
    .accent_color_hex = 0x00B865,
    .page_count = 3,
    .on_start = obd2_on_start,
    .on_stop = obd2_on_stop,
    .on_create_page = obd2_on_create_page,
    .on_destroy_page = obd2_on_destroy_page,
    .on_open_settings = obd2_on_open_settings,
    .on_close_settings = obd2_on_close_settings,
    .wants_keep_screen_on = obd2_wants_keep_screen_on,
    .on_periodic_tick = obd2_on_periodic_tick,
    .on_hid_event = obd2_on_hid_event,
};

const app_desc_t *app_obd2_get_desc(void)
{
    return &s_app_obd2_desc;
}

bool app_obd2_is_running(void)
{
    return s_ctx != NULL;
}

bool app_obd2_is_sim_mode(void)
{
    return (s_ctx != NULL) && obd_reader_is_sim_mode();
}

void app_obd2_set_sim_mode(bool enabled)
{
    if (s_ctx == NULL) return;
    obd_reader_set_sim_mode(enabled);
    refresh_ui();
}

obd_priority_t app_obd2_get_priority(void)
{
    return obd_reader_get_priority();
}

car_state_t app_obd2_get_car_state(void)
{
    return obd_reader_get_car_state();
}

void app_obd2_get_stack_hwm(int *out_reader_bytes, int *out_logger_bytes)
{
    if (out_reader_bytes != NULL) {
        *out_reader_bytes = (s_ctx != NULL) ? obd_reader_get_stack_hwm_bytes() : -1;
    }
    if (out_logger_bytes != NULL) {
        *out_logger_bytes = (s_ctx != NULL) ? obd_logger_get_stack_hwm_bytes() : -1;
    }
}
