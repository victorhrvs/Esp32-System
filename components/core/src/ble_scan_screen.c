#include "ble_scan_screen.h"
#include "ui_flex_list.h"
#include "ble_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_lvgl_port.h"
#endif

static const char *TAG = "ble_scan_screen";

#ifndef HOST_TESTING

static lv_obj_t *s_list = NULL;
static lv_obj_t *s_status_lbl = NULL;
static ble_service_device_t *s_sorted = NULL;
static int s_sorted_count = 0;
static bool s_list_dirty = false;
static char s_pending_status[64] = {0};
static bool s_status_dirty = false;
static lv_timer_t *s_sync_timer = NULL;

static int cmp_rssi_desc(const void *a, const void *b)
{
    const ble_service_device_t *da = (const ble_service_device_t *)a;
    const ble_service_device_t *db = (const ble_service_device_t *)b;
    return db->rssi - da->rssi;
}

static void on_ble_list_update(void)
{
    s_list_dirty = true;
}

static void on_ble_status_update(const char *status)
{
    if (status == NULL) {
        return;
    }
    snprintf(s_pending_status, sizeof(s_pending_status), "%s", status);
    s_status_dirty = true;
}

static void device_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_sorted != NULL && idx >= 0 && idx < s_sorted_count) {
        ESP_LOGI(TAG, "Connecting to selected BLE device idx=%d", idx);
        (void)ble_service_connect_mac(s_sorted[idx].mac);
    }
}

static void rescan_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ble_service_disconnect();
    (void)ble_service_start_scan();
}

static void rebuild_list(void)
{
    if (s_list == NULL || s_sorted == NULL) {
        return;
    }

    int count = ble_service_get_discovered_devices(s_sorted, BLE_SERVICE_MAX_DEVICES);
    if (count < 0) {
        count = 0;
    }
    s_sorted_count = count;
    if (count > 1) {
        qsort(s_sorted, (size_t)count, sizeof(ble_service_device_t), cmp_rssi_desc);
    }

    lv_obj_clean(s_list);
    if (count == 0) {
        lv_obj_t *empty = lv_label_create(s_list);
        lv_label_set_text(empty, ble_service_is_scanning()
                                     ? "Procurando dispositivos BLE..."
                                     : "Nenhum dispositivo encontrado");
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(empty, lv_color_make(150, 160, 180), 0);
        return;
    }

    for (int i = 0; i < count; i++) {
        char text[88];
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 s_sorted[i].mac[0], s_sorted[i].mac[1], s_sorted[i].mac[2],
                 s_sorted[i].mac[3], s_sorted[i].mac[4], s_sorted[i].mac[5]);
        if (s_sorted[i].name[0] != '\0') {
            snprintf(text, sizeof(text), "%.31s\n%s [%d dBm]", s_sorted[i].name, mac, s_sorted[i].rssi);
        } else {
            snprintf(text, sizeof(text), "Disp. Desconhecido\n%s [%d dBm]", mac, s_sorted[i].rssi);
        }

        lv_obj_t *btn = ui_flex_list_add_button(s_list, LV_SYMBOL_BLUETOOTH, text);
        lv_obj_add_event_cb(btn, device_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

static void sync_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_status_dirty && s_status_lbl != NULL) {
        s_status_dirty = false;
        lv_label_set_text(s_status_lbl, s_pending_status);
    }
    if (s_list_dirty) {
        s_list_dirty = false;
        rebuild_list();
    }
}

void ble_scan_screen_init(lv_obj_t *parent)
{
    if (parent == NULL) {
        return;
    }
    ble_scan_screen_deinit();

    s_sorted = calloc(BLE_SERVICE_MAX_DEVICES, sizeof(ble_service_device_t));
    if (s_sorted == NULL) {
        ESP_LOGE(TAG, "Out of memory for BLE scan list");
        return;
    }

    s_list = ui_flex_list_create(parent);
    lv_obj_set_size(s_list, 304, 102);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(s_list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(s_list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(s_list, 1, 0);
    lv_obj_set_style_radius(s_list, 6, 0);
    lv_obj_set_style_pad_all(s_list, 4, 0);

    s_status_lbl = lv_label_create(parent);
    lv_label_set_text(s_status_lbl, "Iniciando busca...");
    lv_obj_set_style_text_font(s_status_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_LEFT, 12, -8);

    lv_obj_t *rescan = lv_button_create(parent);
    lv_obj_set_size(rescan, 30, 26);
    lv_obj_align(rescan, LV_ALIGN_BOTTOM_RIGHT, -10, -4);
    lv_obj_set_style_bg_color(rescan, lv_color_make(0, 86, 165), 0);
    lv_obj_set_style_radius(rescan, 13, 0);
    lv_obj_set_ext_click_area(rescan, 8);
    lv_obj_add_event_cb(rescan, rescan_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ico = lv_label_create(rescan);
    lv_label_set_text(ico, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(ico, &lv_font_montserrat_12, 0);
    lv_obj_center(ico);

    ble_service_callbacks_t cbs = {
        .on_scan_list_update = on_ble_list_update,
        .on_status_update = on_ble_status_update,
    };
    ble_service_register_callbacks(&cbs);
    (void)ble_service_acquire();
    (void)ble_service_start_scan();

    s_list_dirty = true;
    rebuild_list();
    s_sync_timer = lv_timer_create(sync_timer_cb, 150, NULL);
}

void ble_scan_screen_deinit(void)
{
    if (s_sync_timer != NULL) {
        lv_timer_del(s_sync_timer);
        s_sync_timer = NULL;
    }
    ble_service_callbacks_t empty = {0};
    ble_service_register_callbacks(&empty);
    ble_service_stop_scan();
    if (ble_service_is_active()) {
        ble_service_release();
    }
    free(s_sorted);
    s_sorted = NULL;
    s_sorted_count = 0;
    s_list = NULL;
    s_status_lbl = NULL;
    s_list_dirty = false;
    s_status_dirty = false;
}

#else
void ble_scan_screen_init(lv_obj_t *parent) { (void)parent; }
void ble_scan_screen_deinit(void) {}
#endif
