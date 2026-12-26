#include "ble_scan_screen.h"
#include "ui_flex_list.h"
#include "ble_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "ble_scan_screen";

#ifndef HOST_TESTING

static lv_obj_t *s_list = NULL;
static lv_obj_t *s_status_lbl = NULL;
static lv_obj_t *s_filter_lbl = NULL;
static ble_service_device_t *s_sorted = NULL;
static int s_sorted_count = 0;
static system_paired_hid_t s_paired[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
static int s_paired_count = 0;
static bool s_filter_hid_only = false;
static bool s_list_dirty = false;
static char s_pending_status[64] = {0};
static bool s_status_dirty = false;
static lv_timer_t *s_sync_timer = NULL;

static const char *hid_type_tag(uint8_t t)
{
    switch (t) {
        case BLE_HID_TYPE_KEYBOARD: return "[Teclado] ";
        case BLE_HID_TYPE_MOUSE:    return "[Mouse] ";
        case BLE_HID_TYPE_GAMEPAD:  return "[Controle] ";
        case BLE_HID_TYPE_COMBO:    return "[HID] ";
        default:                    return "";
    }
}

static int cmp_device_order(const void *a, const void *b)
{
    const ble_service_device_t *da = (const ble_service_device_t *)a;
    const ble_service_device_t *db = (const ble_service_device_t *)b;
    if (da->is_hid != db->is_hid) {
        return da->is_hid ? -1 : 1;
    }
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
        ESP_LOGI(TAG, "Connecting to selected BLE device idx=%d (hid=%d)", idx, (int)s_sorted[idx].is_hid);
        if (s_sorted[idx].is_hid) {
            (void)ble_service_connect_hid(s_sorted[idx].mac, s_sorted[idx].addr_type, s_sorted[idx].hid_type);
        } else {
            (void)ble_service_connect_mac(s_sorted[idx].mac);
        }
    }
}

static void paired_toggle_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_paired_count) {
        return;
    }
    if (ble_service_is_mac_connected(s_paired[idx].mac)) {
        ble_service_disconnect_hid(s_paired[idx].mac);
    } else {
        (void)ble_service_connect_hid(s_paired[idx].mac,
                                      s_paired[idx].addr_type,
                                      (ble_hid_type_t)s_paired[idx].hid_type);
    }
    s_list_dirty = true;
}

static void paired_forget_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_paired_count) {
        return;
    }
    (void)ble_service_forget_paired_hid(s_paired[idx].mac);
    s_list_dirty = true;
}

static void filter_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    s_filter_hid_only = !s_filter_hid_only;
    if (s_filter_lbl != NULL) {
        lv_label_set_text(s_filter_lbl, s_filter_hid_only ? "So HID" : "Todos");
    }
    s_list_dirty = true;
}

static void rescan_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    (void)ble_service_start_scan();
}

static void rebuild_list(void)
{
    if (s_list == NULL || s_sorted == NULL) {
        return;
    }

    lv_obj_clean(s_list);

    s_paired_count = ble_service_get_paired_hids(s_paired, SYSTEM_CONFIG_MAX_PAIRED_HIDS);
    if (s_paired_count > 0) {
        lv_obj_t *hdr = lv_label_create(s_list);
        lv_label_set_text(hdr, "HID Pareados");
        lv_obj_set_style_text_font(hdr, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(hdr, lv_color_make(0, 180, 255), 0);

        for (int i = 0; i < s_paired_count; i++) {
            bool conn = ble_service_is_mac_connected(s_paired[i].mac);
            lv_obj_t *row = lv_obj_create(s_list);
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(row, 0, 0);
            lv_obj_set_style_pad_all(row, 0, 0);
            lv_obj_set_style_pad_column(row, 4, 0);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_scrollable(row, false);

            char text[88];
            snprintf(text, sizeof(text), "%s%.22s [%s]",
                     hid_type_tag(s_paired[i].hid_type),
                     s_paired[i].name[0] != '\0' ? s_paired[i].name : "HID",
                     conn ? "OK" : "Off");

            lv_obj_t *btn = ui_flex_list_add_button(row, LV_SYMBOL_KEYBOARD, text);
            lv_obj_set_flex_grow(btn, 1);
            lv_obj_set_style_border_color(btn, conn ? lv_color_make(0, 168, 89) : lv_color_make(0, 100, 180), 0);
            lv_obj_add_event_cb(btn, paired_toggle_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

            lv_obj_t *del = lv_button_create(row);
            lv_obj_set_size(del, 28, 28);
            lv_obj_set_style_bg_color(del, lv_color_make(120, 32, 32), 0);
            lv_obj_set_style_radius(del, 6, 0);
            lv_obj_set_style_shadow_width(del, 0, 0);
            lv_obj_add_event_cb(del, paired_forget_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            lv_obj_t *dl = lv_label_create(del);
            lv_label_set_text(dl, LV_SYMBOL_TRASH);
            lv_obj_set_style_text_font(dl, &lv_font_montserrat_10, 0);
            lv_obj_center(dl);
        }
    }

    int count = ble_service_get_discovered_devices(s_sorted, BLE_SERVICE_MAX_DEVICES);
    if (count < 0) {
        count = 0;
    }
    s_sorted_count = count;
    if (count > 1) {
        qsort(s_sorted, (size_t)count, sizeof(ble_service_device_t), cmp_device_order);
    }

    int shown = 0;
    for (int i = 0; i < count; i++) {
        if (s_filter_hid_only && !s_sorted[i].is_hid) {
            continue;
        }
        char text[96];
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 s_sorted[i].mac[0], s_sorted[i].mac[1], s_sorted[i].mac[2],
                 s_sorted[i].mac[3], s_sorted[i].mac[4], s_sorted[i].mac[5]);
        snprintf(text, sizeof(text), "%s%.26s\n%s [%d dBm]",
                 s_sorted[i].is_hid ? hid_type_tag((uint8_t)s_sorted[i].hid_type) : "",
                 s_sorted[i].name[0] != '\0' ? s_sorted[i].name : "Disp. Desconhecido",
                 mac,
                 s_sorted[i].rssi);

        lv_obj_t *btn = ui_flex_list_add_button(s_list, LV_SYMBOL_BLUETOOTH, text);
        if (s_sorted[i].is_hid) {
            lv_obj_set_style_border_color(btn, lv_color_make(0, 140, 255), 0);
        }
        lv_obj_add_event_cb(btn, device_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        shown++;
    }

    if (shown == 0) {
        lv_obj_t *empty = lv_label_create(s_list);
        lv_label_set_text(empty, ble_service_is_scanning()
                                     ? "Procurando dispositivos BLE..."
                                     : (s_filter_hid_only ? "Nenhum HID encontrado" : "Nenhum dispositivo encontrado"));
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(empty, lv_color_make(150, 160, 180), 0);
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
    lv_obj_set_style_text_font(s_status_lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_LEFT, 10, -10);

    lv_obj_t *filter = lv_button_create(parent);
    lv_obj_set_size(filter, 58, 24);
    lv_obj_align(filter, LV_ALIGN_BOTTOM_RIGHT, -46, -5);
    lv_obj_set_style_bg_color(filter, lv_color_make(45, 48, 64), 0);
    lv_obj_set_style_radius(filter, 6, 0);
    lv_obj_set_ext_click_area(filter, 6);
    lv_obj_add_event_cb(filter, filter_click_cb, LV_EVENT_CLICKED, NULL);
    s_filter_lbl = lv_label_create(filter);
    lv_label_set_text(s_filter_lbl, s_filter_hid_only ? "So HID" : "Todos");
    lv_obj_set_style_text_font(s_filter_lbl, &lv_font_montserrat_10, 0);
    lv_obj_center(s_filter_lbl);

    lv_obj_t *rescan = lv_button_create(parent);
    lv_obj_set_size(rescan, 30, 24);
    lv_obj_align(rescan, LV_ALIGN_BOTTOM_RIGHT, -10, -5);
    lv_obj_set_style_bg_color(rescan, lv_color_make(0, 86, 165), 0);
    lv_obj_set_style_radius(rescan, 12, 0);
    lv_obj_set_ext_click_area(rescan, 6);
    lv_obj_add_event_cb(rescan, rescan_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ico = lv_label_create(rescan);
    lv_label_set_text(ico, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(ico, &lv_font_montserrat_12, 0);
    lv_obj_center(ico);

    ble_service_set_scan_callbacks(on_ble_list_update, on_ble_status_update);
    (void)ble_service_acquire();
    (void)ble_service_start_scan();

    s_list_dirty = false;
    rebuild_list();
    s_sync_timer = lv_timer_create(sync_timer_cb, 150, NULL);
}

void ble_scan_screen_deinit(void)
{
    if (s_sync_timer != NULL) {
        lv_timer_del(s_sync_timer);
        s_sync_timer = NULL;
    }
    ble_service_set_scan_callbacks(NULL, NULL);
    ble_service_stop_scan();
    if (ble_service_is_active()) {
        ble_service_release();
    }
    free(s_sorted);
    s_sorted = NULL;
    s_sorted_count = 0;
    s_paired_count = 0;
    s_list = NULL;
    s_status_lbl = NULL;
    s_filter_lbl = NULL;
    s_list_dirty = false;
    s_status_dirty = false;
}

#else
void ble_scan_screen_init(lv_obj_t *parent) { (void)parent; }
void ble_scan_screen_deinit(void) {}
#endif
