#include "wifi_config_screen.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"
#include "wifi_service.h"
#include "ui_fonts.h"
#include "system_config_storage.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ui_fonts.h"

static const char *TAG = "wifi_config_screen";

#ifndef HOST_TESTING

#if !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "ui_fonts.h"
#include "freertos/task.h"
#include "ui_fonts.h"
#endif

static lv_obj_t *s_list = NULL;
static lv_obj_t *s_status_lbl = NULL;
static lv_timer_t *s_poll_timer = NULL;

static bool s_wifi_acquired = false;
static bool s_narrow = false;
static int32_t s_disp_w = 320;
static uint32_t s_gen = 0U;

static system_wifi_network_t s_saved[SYSTEM_CONFIG_MAX_WIFI_NETWORKS];
static int s_saved_count = 0;

static wifi_scan_ap_t s_scan_results[WIFI_SERVICE_MAX_SCAN_RESULTS];
static int s_scan_count = 0;

static volatile bool s_scanning = false;
static volatile bool s_testing = false;
static volatile bool s_scan_done_flag = false;
static volatile uint32_t s_scan_done_gen = 0U;
static wifi_scan_ap_t s_scan_buf[WIFI_SERVICE_MAX_SCAN_RESULTS];
static int s_scan_buf_count = 0;

static volatile bool s_test_done_flag = false;
static volatile uint32_t s_test_done_gen = 0U;
static volatile bool s_test_done_ok = false;
static char s_test_done_ssid[SYSTEM_CONFIG_WIFI_SSID_LEN] = {0};

static char s_pending_ssid[SYSTEM_CONFIG_WIFI_SSID_LEN] = {0};
static char s_manual_ssid[SYSTEM_CONFIG_WIFI_SSID_LEN] = {0};
static char s_pending_del_ssid[SYSTEM_CONFIG_WIFI_SSID_LEN] = {0};

static void set_status(const char *msg, lv_color_t color)
{
    if (s_status_lbl != NULL && msg != NULL) {
        lv_label_set_text(s_status_lbl, msg);
        lv_obj_set_style_text_color(s_status_lbl, color, 0);
    }
}

static void rebuild_list(void);

static void on_ap_password_done(bool confirmed, const char *text, void *user_data)
{
    (void)user_data;
    if (!confirmed || s_pending_ssid[0] == '\0') {
        return;
    }
    if (system_config_upsert_wifi_network(s_pending_ssid, text != NULL ? text : "")) {
        char buf[64];
        snprintf(buf, sizeof(buf), "Salva: %s", s_pending_ssid);
        set_status(buf, lv_color_make(0, 185, 95));
        rebuild_list();
    } else {
        set_status("Falha ao salvar rede", lv_color_make(230, 70, 70));
    }
}

static void on_manual_password_done(bool confirmed, const char *text, void *user_data)
{
    (void)user_data;
    if (!confirmed || s_manual_ssid[0] == '\0') {
        return;
    }
    if (system_config_upsert_wifi_network(s_manual_ssid, text != NULL ? text : "")) {
        char buf[64];
        snprintf(buf, sizeof(buf), "Salva: %s", s_manual_ssid);
        set_status(buf, lv_color_make(0, 185, 95));
        rebuild_list();
    } else {
        set_status("Falha ao salvar rede", lv_color_make(230, 70, 70));
    }
}

static void on_manual_ssid_done(bool confirmed, const char *text, void *user_data)
{
    (void)user_data;
    if (!confirmed || text == NULL || text[0] == '\0') {
        return;
    }
    snprintf(s_manual_ssid, sizeof(s_manual_ssid), "%s", text);
    ui_keyboard_opts_t pwd_opts = {
        .title = s_manual_ssid,
        .initial_text = "",
        .placeholder = "Senha (vazia=aberta)",
        .mode = UI_KBD_MODE_PASSWORD,
        .max_len = 63U,
        .allow_empty = true,
    };
    (void)shell_ui_show_keyboard(&pwd_opts, on_manual_password_done, NULL);
}

#if !defined(PC_SIMULATOR)
typedef struct {
    uint32_t gen;
} scan_task_arg_t;

typedef struct {
    uint32_t gen;
    char ssid[SYSTEM_CONFIG_WIFI_SSID_LEN];
    char password[SYSTEM_CONFIG_WIFI_PASS_LEN];
} test_task_arg_t;

static scan_task_arg_t s_scan_arg = {0};
static test_task_arg_t s_test_arg = {0};

static void wifi_scan_task(void *arg)
{
    scan_task_arg_t *p = (scan_task_arg_t *)arg;
    uint32_t gen = p->gen;
    int found = wifi_service_scan(s_scan_buf, WIFI_SERVICE_MAX_SCAN_RESULTS);
    s_scan_buf_count = found;
    s_scan_done_gen = gen;
    s_scan_done_flag = true;
    s_scanning = false;
    wifi_service_release();
    vTaskDelete(NULL);
}

static void wifi_test_task(void *arg)
{
    test_task_arg_t *p = (test_task_arg_t *)arg;
    uint32_t gen = p->gen;
    bool ok = wifi_service_test_connect(p->ssid, p->password, 8000U);
    snprintf(s_test_done_ssid, sizeof(s_test_done_ssid), "%s", p->ssid);
    s_test_done_ok = ok;
    s_test_done_gen = gen;
    s_test_done_flag = true;
    s_testing = false;
    wifi_service_release();
    vTaskDelete(NULL);
}
#endif

void wifi_config_screen_trigger_scan(void)
{
    if (!s_wifi_acquired || s_scanning || s_testing) {
        return;
    }
    set_status("Buscando redes Wi-Fi...", lv_color_make(255, 200, 0));
#if !defined(PC_SIMULATOR)
    if (!wifi_service_acquire()) {
        set_status("Erro ao iniciar Wi-Fi", lv_color_make(230, 70, 70));
        return;
    }
    s_scanning = true;
    s_scan_arg.gen = s_gen;
    if (xTaskCreate(wifi_scan_task, "wifi_scan", 4096, &s_scan_arg, 4, NULL) != pdPASS) {
        s_scanning = false;
        wifi_service_release();
        set_status("Falha ao criar task de scan", lv_color_make(230, 70, 70));
        return;
    }
    rebuild_list();
#else
    s_scanning = true;
    s_scan_count = wifi_service_scan(s_scan_results, WIFI_SERVICE_MAX_SCAN_RESULTS);
    s_scanning = false;
    char msg[48];
    snprintf(msg, sizeof(msg), "%d rede(s) encontrada(s)", s_scan_count);
    set_status(msg, lv_color_make(180, 195, 225));
    rebuild_list();
#endif
}

void wifi_config_screen_trigger_manual_add(void)
{
    s_manual_ssid[0] = '\0';
    ui_keyboard_opts_t ssid_opts = {
        .title = "SSID",
        .initial_text = "",
        .placeholder = "Nome da rede",
        .mode = UI_KBD_MODE_TEXT,
        .max_len = 32U,
        .allow_empty = false,
    };
    (void)shell_ui_show_keyboard(&ssid_opts, on_manual_ssid_done, NULL);
}

void wifi_config_screen_trigger_test_network(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0' || !s_wifi_acquired || s_scanning || s_testing) {
        return;
    }
    char msg[64];
    snprintf(msg, sizeof(msg), "Testando %s...", ssid);
    set_status(msg, lv_color_make(255, 200, 0));
#if !defined(PC_SIMULATOR)
    if (!wifi_service_acquire()) {
        set_status("Erro ao iniciar Wi-Fi", lv_color_make(230, 70, 70));
        return;
    }
    s_testing = true;
    s_test_arg.gen = s_gen;
    snprintf(s_test_arg.ssid, sizeof(s_test_arg.ssid), "%s", ssid);
    snprintf(s_test_arg.password, sizeof(s_test_arg.password), "%s", password != NULL ? password : "");
    if (xTaskCreate(wifi_test_task, "wifi_test", 4096, &s_test_arg, 4, NULL) != pdPASS) {
        s_testing = false;
        wifi_service_release();
        set_status("Falha ao testar rede", lv_color_make(230, 70, 70));
    }
#else
    s_testing = true;
    bool ok = wifi_service_test_connect(ssid, password, 3000U);
    s_testing = false;
    snprintf(msg, sizeof(msg), ok ? "OK: %s" : "Falha: %s", ssid);
    set_status(msg, ok ? lv_color_make(0, 185, 95) : lv_color_make(230, 70, 70));
#endif
}

static void scan_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        wifi_config_screen_trigger_scan();
    }
}

static void manual_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        wifi_config_screen_trigger_manual_add();
    }
}

static void saved_test_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < s_saved_count) {
        wifi_config_screen_trigger_test_network(s_saved[idx].ssid, s_saved[idx].password);
    }
}

static void on_saved_remove_confirmed(bool confirmed, void *user_data)
{
    (void)user_data;
    if (!confirmed || s_pending_del_ssid[0] == '\0') {
        s_pending_del_ssid[0] = '\0';
        return;
    }
    char removed[SYSTEM_CONFIG_WIFI_SSID_LEN];
    snprintf(removed, sizeof(removed), "%s", s_pending_del_ssid);
    s_pending_del_ssid[0] = '\0';
    if (system_config_remove_wifi_network(removed)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "Removida: %s", removed);
        set_status(msg, lv_color_make(190, 200, 225));
        rebuild_list();
    }
}

static void saved_remove_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < s_saved_count) {
        snprintf(s_pending_del_ssid, sizeof(s_pending_del_ssid), "%s", s_saved[idx].ssid);
        static char s_del_msg[72];
        snprintf(s_del_msg, sizeof(s_del_msg), "Remover '%s'?", s_pending_del_ssid);
        ui_confirm_opts_t opts = {
            .title = "Excluir rede?",
            .message = s_del_msg,
            .confirm_label = "Excluir",
            .cancel_label = "Cancelar",
            .destructive = true,
        };
        (void)shell_ui_show_confirm(&opts, on_saved_remove_confirmed, NULL);
    }
}

static void scan_ap_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_scan_count) {
        return;
    }
    const wifi_scan_ap_t *ap = &s_scan_results[idx];
    if (ap->is_open) {
        if (system_config_upsert_wifi_network(ap->ssid, "")) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Salva (aberta): %s", ap->ssid);
            set_status(msg, lv_color_make(0, 185, 95));
            rebuild_list();
        } else {
            set_status("Falha ao salvar rede", lv_color_make(230, 70, 70));
        }
        return;
    }

    snprintf(s_pending_ssid, sizeof(s_pending_ssid), "%s", ap->ssid);
    ui_keyboard_opts_t pwd_opts = {
        .title = s_pending_ssid,
        .initial_text = "",
        .placeholder = "Senha Wi-Fi",
        .mode = UI_KBD_MODE_PASSWORD,
        .max_len = 63U,
        .allow_empty = false,
    };
    (void)shell_ui_show_keyboard(&pwd_opts, on_ap_password_done, NULL);
}

static void add_section_header(const char *text)
{
    lv_obj_t *lbl = lv_label_create(s_list);
    lv_label_set_text(lbl, text);
    lv_obj_set_width(lbl, lv_pct(100));
    lv_obj_set_style_text_font(lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(120, 165, 220), 0);
    lv_obj_set_style_pad_hor(lbl, 4, 0);
    lv_obj_set_style_pad_top(lbl, 3, 0);
    lv_obj_set_style_pad_bottom(lbl, 1, 0);
}

static void rebuild_list(void)
{
    if (s_list == NULL) {
        return;
    }
    lv_obj_clean(s_list);

    s_saved_count = system_config_load_wifi_networks(s_saved, SYSTEM_CONFIG_MAX_WIFI_NETWORKS);

    char hdr[48];
    snprintf(hdr, sizeof(hdr), "Redes salvas (%d/%d)", s_saved_count, SYSTEM_CONFIG_MAX_WIFI_NETWORKS);
    add_section_header(hdr);

    if (s_saved_count == 0) {
        lv_obj_t *empty = lv_label_create(s_list);
        lv_label_set_text(empty, "Nenhuma rede cadastrada");
        lv_obj_set_style_text_font(empty, &ui_font_10, 0);
        lv_obj_set_style_text_color(empty, lv_color_make(135, 142, 160), 0);
        lv_obj_set_style_pad_hor(empty, 6, 0);
        lv_obj_set_style_pad_ver(empty, 2, 0);
    } else {
        for (int i = 0; i < s_saved_count; i++) {
            lv_obj_t *row = lv_obj_create(s_list);
            lv_obj_set_size(row, lv_pct(100), s_narrow ? 30 : 32);
            lv_obj_set_style_bg_color(row, lv_color_make(32, 36, 48), 0);
            lv_obj_set_style_border_color(row, lv_color_make(58, 64, 84), 0);
            lv_obj_set_style_border_width(row, 1, 0);
            lv_obj_set_style_radius(row, 6, 0);
            lv_obj_set_style_pad_hor(row, 5, 0);
            lv_obj_set_style_pad_ver(row, 2, 0);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(row, 4, 0);
            lv_obj_set_scrollable(row, false);

            lv_obj_t *ssid_lbl = lv_label_create(row);
            lv_label_set_text(ssid_lbl, s_saved[i].ssid);
            lv_obj_set_flex_grow(ssid_lbl, 1);
            lv_label_set_long_mode(ssid_lbl, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_style_text_font(ssid_lbl, s_narrow ? &ui_font_10 : &ui_font_12, 0);
            lv_obj_set_style_text_color(ssid_lbl, lv_color_make(235, 240, 250), 0);

            lv_obj_t *btn_test = lv_button_create(row);
            lv_obj_set_size(btn_test, s_narrow ? 42 : 52, 22);
            lv_obj_set_style_bg_color(btn_test, lv_color_make(0, 110, 190), 0);
            lv_obj_set_style_border_width(btn_test, 0, 0);
            lv_obj_set_style_radius(btn_test, 4, 0);
            lv_obj_set_style_shadow_width(btn_test, 0, 0);
            lv_obj_set_style_pad_all(btn_test, 0, 0);
            lv_obj_add_event_cb(btn_test, saved_test_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            lv_obj_t *tl = lv_label_create(btn_test);
            lv_label_set_text(tl, s_narrow ? "Test" : "Testar");
            lv_obj_set_style_text_font(tl, &ui_font_10, 0);
            lv_obj_center(tl);

            lv_obj_t *btn_del = lv_button_create(row);
            lv_obj_set_size(btn_del, 24, 22);
            lv_obj_set_style_bg_color(btn_del, lv_color_make(170, 40, 40), 0);
            lv_obj_set_style_border_width(btn_del, 0, 0);
            lv_obj_set_style_radius(btn_del, 4, 0);
            lv_obj_set_style_shadow_width(btn_del, 0, 0);
            lv_obj_set_style_pad_all(btn_del, 0, 0);
            lv_obj_add_event_cb(btn_del, saved_remove_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            lv_obj_t *dl = lv_label_create(btn_del);
            lv_label_set_text(dl, LV_SYMBOL_TRASH);
            lv_obj_set_style_text_font(dl, &ui_font_10, 0);
            lv_obj_center(dl);
        }
    }

    add_section_header(s_scanning ? "Buscando redes..." : "Redes proximas");

    if (!s_scanning && s_scan_count == 0) {
        lv_obj_t *none = lv_label_create(s_list);
        lv_label_set_text(none, "Nenhuma rede encontrada");
        lv_obj_set_style_text_font(none, &ui_font_10, 0);
        lv_obj_set_style_text_color(none, lv_color_make(135, 142, 160), 0);
        lv_obj_set_style_pad_hor(none, 6, 0);
        lv_obj_set_style_pad_ver(none, 2, 0);
    } else {
        for (int i = 0; i < s_scan_count; i++) {
            char line[64];
            if (s_narrow) {
                snprintf(line, sizeof(line), "%s%.32s (%d)",
                         s_scan_results[i].is_open ? "[Ab] " : "[*] ",
                         s_scan_results[i].ssid,
                         (int)s_scan_results[i].rssi);
            } else {
                snprintf(line, sizeof(line), "%s%.32s (%d dBm)",
                         s_scan_results[i].is_open ? "[Aberta] " : "[*] ",
                         s_scan_results[i].ssid,
                         (int)s_scan_results[i].rssi);
            }
            lv_obj_t *btn = ui_flex_list_add_button(s_list, LV_SYMBOL_WIFI, line);
            lv_obj_set_style_pad_hor(btn, s_narrow ? 4 : 6, 0);
            lv_obj_set_style_text_font(btn, s_narrow ? &ui_font_10 : &ui_font_12, 0);
            lv_obj_add_event_cb(btn, scan_ap_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
    }
    (void)s_disp_w;
}

static void poll_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_scan_done_flag) {
        s_scan_done_flag = false;
        if (s_scan_done_gen == s_gen) {
            s_scan_count = s_scan_buf_count;
            if (s_scan_count > 0) {
                memcpy(s_scan_results, s_scan_buf, (size_t)s_scan_count * sizeof(wifi_scan_ap_t));
            }
            char msg[48];
            snprintf(msg, sizeof(msg), "%d rede(s) encontrada(s)", s_scan_count);
            set_status(msg, lv_color_make(180, 195, 225));
            rebuild_list();
        }
    }
    if (s_test_done_flag) {
        s_test_done_flag = false;
        if (s_test_done_gen == s_gen) {
            char msg[64];
            snprintf(msg, sizeof(msg), s_test_done_ok ? "OK: %s" : "Falha: %s", s_test_done_ssid);
            set_status(msg, s_test_done_ok ? lv_color_make(0, 185, 95) : lv_color_make(230, 70, 70));
        }
    }
}

void wifi_config_screen_init(lv_obj_t *parent)
{
    if (parent == NULL) {
        return;
    }
    wifi_config_screen_deinit();

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    s_disp_w = dw;
    s_narrow = (dw < 240);
    s_scan_count = 0;

    /* Barra de acoes: Buscar / + Manual */
    int32_t act_h = 26;
    lv_obj_t *act_bar = lv_obj_create(parent);
    lv_obj_set_size(act_bar, dw - 8, act_h);
    lv_obj_align(act_bar, LV_ALIGN_TOP_MID, 0, 3);
    lv_obj_set_style_bg_opa(act_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(act_bar, 0, 0);
    lv_obj_set_style_pad_all(act_bar, 0, 0);
    lv_obj_set_flex_flow(act_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(act_bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(act_bar, 6, 0);
    lv_obj_set_scrollable(act_bar, false);

    lv_obj_t *btn_scan = lv_button_create(act_bar);
    lv_obj_set_height(btn_scan, act_h);
    lv_obj_set_flex_grow(btn_scan, 1);
    lv_obj_set_style_bg_color(btn_scan, lv_color_make(38, 44, 62), 0);
    lv_obj_set_style_border_color(btn_scan, lv_color_make(68, 76, 102), 0);
    lv_obj_set_style_border_width(btn_scan, 1, 0);
    lv_obj_set_style_radius(btn_scan, 6, 0);
    lv_obj_set_style_shadow_width(btn_scan, 0, 0);
    lv_obj_add_event_cb(btn_scan, scan_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *scan_lbl = lv_label_create(btn_scan);
    lv_label_set_text(scan_lbl, LV_SYMBOL_REFRESH " Buscar");
    lv_obj_set_style_text_font(scan_lbl, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_center(scan_lbl);

    lv_obj_t *btn_manual = lv_button_create(act_bar);
    lv_obj_set_height(btn_manual, act_h);
    lv_obj_set_flex_grow(btn_manual, 1);
    lv_obj_set_style_bg_color(btn_manual, lv_color_make(0, 115, 70), 0);
    lv_obj_set_style_border_color(btn_manual, lv_color_make(0, 155, 90), 0);
    lv_obj_set_style_border_width(btn_manual, 1, 0);
    lv_obj_set_style_radius(btn_manual, 6, 0);
    lv_obj_set_style_shadow_width(btn_manual, 0, 0);
    lv_obj_add_event_cb(btn_manual, manual_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *man_lbl = lv_label_create(btn_manual);
    lv_label_set_text(man_lbl, s_narrow ? (LV_SYMBOL_PLUS " Manual") : (LV_SYMBOL_PLUS " Rede manual"));
    lv_obj_set_style_text_font(man_lbl, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_center(man_lbl);

    int32_t status_h = 18;
    int32_t list_h = body_h - act_h - status_h - 10;
    if (list_h < 60) list_h = 60;

    s_list = ui_flex_list_create(parent);
    lv_obj_set_size(s_list, dw - 8, list_h);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, act_h + 7);
    lv_obj_set_style_bg_color(s_list, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(s_list, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(s_list, 1, 0);
    lv_obj_set_style_radius(s_list, 6, 0);
    lv_obj_set_style_pad_all(s_list, 4, 0);

    s_status_lbl = lv_label_create(parent);
    lv_label_set_text(s_status_lbl, "Iniciando Wi-Fi...");
    lv_obj_set_width(s_status_lbl, dw - 12);
    lv_obj_set_style_text_align(s_status_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_status_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(s_status_lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_make(180, 195, 225), 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_MID, 0, -2);

    if (wifi_service_acquire()) {
        s_wifi_acquired = true;
        s_poll_timer = lv_timer_create(poll_timer_cb, 150, NULL);
        rebuild_list();
        wifi_config_screen_trigger_scan();
    } else {
        set_status("Falha ao ligar Wi-Fi", lv_color_make(230, 70, 70));
        rebuild_list();
    }
    ESP_LOGI(TAG, "Wi-Fi config screen initialized");
}

void wifi_config_screen_deinit(void)
{
    s_gen++;
    if (s_poll_timer != NULL) {
        lv_timer_del(s_poll_timer);
        s_poll_timer = NULL;
    }
    s_list = NULL;
    s_status_lbl = NULL;
    if (s_wifi_acquired) {
        s_wifi_acquired = false;
        wifi_service_release();
    }
}

int wifi_config_screen_get_scan_count(void)
{
    return s_scan_count;
}

#else
void wifi_config_screen_init(lv_obj_t *parent) { (void)parent; }
void wifi_config_screen_deinit(void) {}
int wifi_config_screen_get_scan_count(void) { return 0; }
void wifi_config_screen_trigger_scan(void) {}
void wifi_config_screen_trigger_manual_add(void) {}
void wifi_config_screen_trigger_test_network(const char *ssid, const char *password)
{
    (void)ssid; (void)password;
}
#endif
