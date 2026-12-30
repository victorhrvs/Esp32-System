#include "obd_screens.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "obd_storage.h"
#include "obd_logger.h"
#include "phone_sync.h"
#include "ble_service.h"
#include "ui_flex_list.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_lvgl_port.h"
#endif

#ifndef HOST_TESTING

static lv_obj_t *s_status_lbl = NULL;
static lv_obj_t *s_voff_lbl = NULL;
static lv_obj_t *s_mac_lbl = NULL;
static obd_action_cb_t s_on_changed = NULL;
static bool s_narrow = false;
static volatile uint32_t s_screen_gen = 0U;

static void set_status(const char *msg)
{
    if (s_status_lbl != NULL && msg != NULL) {
        lv_label_set_text(s_status_lbl, msg);
    }
}

static void refresh_voff_lbl(void)
{
    if (s_voff_lbl != NULL) {
        char buf[24];
        snprintf(buf, sizeof(buf), "Offset: %+.1fV", obd_reader_get_voltage_offset());
        lv_label_set_text(s_voff_lbl, buf);
    }
}

static void refresh_mac_lbl(void)
{
    if (s_mac_lbl != NULL) {
        uint8_t mac[6];
        obd_storage_load_mac(mac);
        char buf[40];
        snprintf(buf, sizeof(buf),
                 s_narrow ? "MAC OBD2\n%02X:%02X:%02X:%02X:%02X:%02X" : "MAC: %02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        lv_label_set_text(s_mac_lbl, buf);
    }
}

static void sim_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
        bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        obd_reader_set_sim_mode(en);
        set_status(en ? "Modo Simulacao ATIVO" : "Modo Simulacao OFF");
        if (s_on_changed != NULL) s_on_changed();
    }
}

static void voff_adj_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    int delta_tenth = (int)(intptr_t)lv_event_get_user_data(e);
    float next = obd_storage_clamp_voltage_offset(obd_reader_get_voltage_offset() + (float)delta_tenth * 0.1f);
    obd_reader_set_voltage_offset(next);
    (void)obd_storage_save_voltage_offset(next);
    refresh_voff_lbl();
    set_status("Offset ATRV salvo");
}

static void mac_reset_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    (void)obd_storage_reset_mac_default();
    refresh_mac_lbl();
    set_status("MAC restaurado");
}

static void mac_adopt_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    uint8_t mac[6];
    if (ble_service_get_last_connected_mac(mac)) {
        (void)obd_storage_save_mac(mac);
        refresh_mac_lbl();
        set_status("Ultimo MAC salvo");
    } else {
        set_status("Nenhum BLE recente");
    }
}

static void on_reset_trip_confirmed(bool confirmed, void *user_data)
{
    (void)user_data;
    if (!confirmed) {
        return;
    }
    obd_reader_reset_trip();
    set_status("Viagem zerada");
}

static void reset_trip_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ui_confirm_opts_t opts = {
        .title = "Zerar Viagem?",
        .message = "Apagar dados acumulados da viagem?",
        .confirm_label = "Zerar",
        .cancel_label = "Cancelar",
        .destructive = true,
    };
    (void)shell_ui_show_confirm(&opts, on_reset_trip_confirmed, NULL);
}

static void clear_prio_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    obd_reader_set_priority(OBD_PRIORITY_NONE);
    if (s_on_changed != NULL) s_on_changed();
    set_status("Prioridade limpa");
}

static void on_async_status(const char *msg, bool done, bool ok, void *user_data)
{
    (void)done;
    (void)ok;
    uint32_t gen = (uint32_t)(uintptr_t)user_data;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (lvgl_port_lock(100)) {
        if (gen == s_screen_gen && s_status_lbl != NULL && msg != NULL) {
            lv_label_set_text(s_status_lbl, msg);
        }
        lvgl_port_unlock();
    }
#else
    if (gen == s_screen_gen && s_status_lbl != NULL && msg != NULL) {
        lv_label_set_text(s_status_lbl, msg);
    }
#endif
}

static void list_sd_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ui_sd_files_opts_t opts = {
        .title = "Logs no SD",
        .suffix_filter = NULL,
    };
    (void)shell_ui_show_sd_files_modal(&opts);
}

static void upload_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    set_status("Iniciando upload...");
    (void)obd_logger_start_upload_async(on_async_status, (void *)(uintptr_t)s_screen_gen);
}

static void test_script_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    set_status("Iniciando teste...");
    (void)obd_logger_start_test_apps_script_async(on_async_status, (void *)(uintptr_t)s_screen_gen);
}

static void test_wake_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ble_wake_result_t res = phone_sync_trigger_wake_ex();
    if (res == BLE_WAKE_SENT_GATT) {
        set_status("Wake enviado (GATT)");
    } else if (res == BLE_WAKE_ADVERTISING) {
        set_status("Wake anuncio BLE (30s)");
    } else {
        set_status("Falha wake Android");
    }
}

static lv_obj_t *make_row(lv_obj_t *list, bool narrow, int32_t h)
{
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_set_size(row, lv_pct(100), h);
    lv_obj_set_style_bg_color(row, lv_color_make(35, 35, 48), 0);
    lv_obj_set_style_border_color(row, lv_color_make(60, 60, 80), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 6, 0);
    lv_obj_set_style_pad_hor(row, narrow ? 6 : 8, 0);
    lv_obj_set_style_pad_ver(row, narrow ? 4 : 2, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    return row;
}

static void style_obd_btn(lv_obj_t *btn, bool narrow)
{
    if (narrow) {
        lv_obj_set_style_pad_hor(btn, 6, 0);
        lv_obj_set_style_text_font(btn, &ui_font_10, 0);
    }
}

void obd_settings_screen_create(lv_obj_t *parent, obd_action_cb_t on_state_changed)
{
    if (parent == NULL) return;
    obd_settings_screen_destroy();
    s_screen_gen++;
    s_on_changed = on_state_changed;

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    s_narrow = (dw < 240);
    bool narrow = s_narrow;

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, body_h - 28);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    /* 1. Modo Simulação (linha inteira clicável) */
    (void)ui_flex_list_add_switch(list,
                                  narrow ? "Simulação" : "Modo Simulação",
                                  obd_reader_is_sim_mode(),
                                  sim_sw_cb,
                                  NULL);

    /* 2. Offset Tensao ATRV */
    lv_obj_t *r_voff = make_row(list, narrow, narrow ? 50 : 34);
    if (narrow) {
        lv_obj_set_flex_flow(r_voff, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(r_voff, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(r_voff, 4, 0);
    }
    s_voff_lbl = lv_label_create(r_voff);
    lv_obj_set_style_text_font(s_voff_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_voff_lbl, lv_color_make(235, 238, 245), 0);
    refresh_voff_lbl();

    lv_obj_t *grp = lv_obj_create(r_voff);
    lv_obj_set_size(grp, narrow ? LV_PCT(100) : 96, narrow ? 22 : 26);
    lv_obj_set_style_bg_opa(grp, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grp, 0, 0);
    lv_obj_set_style_pad_all(grp, 0, 0);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, narrow ? LV_FLEX_ALIGN_SPACE_EVENLY : LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(grp, 6, 0);
    lv_obj_set_scrollable(grp, false);

    lv_obj_t *b_minus = lv_button_create(grp);
    lv_obj_set_size(b_minus, narrow ? 56 : 40, narrow ? 20 : 22);
    lv_obj_add_event_cb(b_minus, voff_adj_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *lm = lv_label_create(b_minus);
    lv_label_set_text(lm, "-0.1");
    lv_obj_set_style_text_font(lm, &ui_font_10, 0);
    lv_obj_center(lm);

    lv_obj_t *b_plus = lv_button_create(grp);
    lv_obj_set_size(b_plus, narrow ? 56 : 40, narrow ? 20 : 22);
    lv_obj_add_event_cb(b_plus, voff_adj_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *lp = lv_label_create(b_plus);
    lv_label_set_text(lp, "+0.1");
    lv_obj_set_style_text_font(lp, &ui_font_10, 0);
    lv_obj_center(lp);

    /* 3. MAC OBD2 */
    lv_obj_t *row_mac = narrow ? make_row(list, true, 36) : ui_flex_list_add_button(list, NULL, "");
    if (!narrow) {
        lv_obj_set_clickable(row_mac, false);
    } else {
        lv_obj_set_flex_align(row_mac, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    s_mac_lbl = lv_label_create(row_mac);
    if (narrow) {
        lv_obj_set_width(s_mac_lbl, LV_PCT(100));
        lv_obj_set_style_text_align(s_mac_lbl, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_set_style_text_font(s_mac_lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_mac_lbl, lv_color_make(180, 190, 220), 0);
    refresh_mac_lbl();

    lv_obj_t *b_adopt = ui_flex_list_add_button(list, LV_SYMBOL_BLUETOOTH,
                                                narrow ? "Usar ultimo MAC" : "Usar ultimo MAC BLE");
    style_obd_btn(b_adopt, narrow);
    lv_obj_add_event_cb(b_adopt, mac_adopt_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_rst_mac = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH,
                                                  narrow ? "MAC padrao" : "Restaurar MAC padrao");
    style_obd_btn(b_rst_mac, narrow);
    lv_obj_add_event_cb(b_rst_mac, mac_reset_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_trip = ui_flex_list_add_button(list, LV_SYMBOL_TRASH, "Zerar Viagem");
    style_obd_btn(b_trip, narrow);
    lv_obj_add_event_cb(b_trip, reset_trip_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_prio = ui_flex_list_add_button(list, LV_SYMBOL_CLOSE,
                                               narrow ? "Limpar Priorid." : "Limpar Prioridade");
    style_obd_btn(b_prio, narrow);
    lv_obj_add_event_cb(b_prio, clear_prio_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_sd = ui_flex_list_add_button(list, LV_SYMBOL_SD_CARD, "Listar Logs SD");
    style_obd_btn(b_sd, narrow);
    lv_obj_add_event_cb(b_sd, list_sd_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_up = ui_flex_list_add_button(list, LV_SYMBOL_UPLOAD,
                                             narrow ? "Upload Drive" : "Forcar Upload Drive");
    style_obd_btn(b_up, narrow);
    lv_obj_add_event_cb(b_up, upload_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_ts = ui_flex_list_add_button(list, LV_SYMBOL_WIFI,
                                             narrow ? "Testar Script" : "Testar Apps Script");
    style_obd_btn(b_ts, narrow);
    lv_obj_add_event_cb(b_ts, test_script_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *b_wk = ui_flex_list_add_button(list, LV_SYMBOL_BELL,
                                             narrow ? "Despertar Andr." : "Testar Despertar Android");
    style_obd_btn(b_wk, narrow);
    lv_obj_add_event_cb(b_wk, test_wake_cb, LV_EVENT_CLICKED, NULL);

    s_status_lbl = lv_label_create(parent);
    lv_label_set_text(s_status_lbl, "");
    lv_obj_set_width(s_status_lbl, dw - 12);
    lv_obj_set_style_text_align(s_status_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_status_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(s_status_lbl, narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 190, 220), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
}

void obd_settings_screen_destroy(void)
{
    s_screen_gen++;
    s_status_lbl = NULL;
    s_voff_lbl = NULL;
    s_mac_lbl = NULL;
    s_on_changed = NULL;
}

#else
void obd_settings_screen_create(lv_obj_t *parent, obd_action_cb_t on_state_changed)
{
    (void)parent; (void)on_state_changed;
}
void obd_settings_screen_destroy(void) {}
#endif
