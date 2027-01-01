#include "github_ota_screen.h"
#include "shell_ui.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_flex_list.h"
#include "ota_github.h"
#include "ota_service.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_timer.h"
#endif

static const char *TAG = "github_ota_ui";

#ifndef HOST_TESTING

static github_ota_screen_callbacks_t s_cbs = {0};
static lv_timer_t *s_timer = NULL;
static bool s_include_pre = false;
static bool s_narrow = false;
static bool s_syncing_sw = false;

static lv_obj_t *s_card = NULL;
static lv_obj_t *s_row_pre = NULL;
static lv_obj_t *s_sw_pre = NULL;
static lv_obj_t *s_lbl_main = NULL;
static lv_obj_t *s_lbl_sub = NULL;
static lv_obj_t *s_bar = NULL;
static lv_obj_t *s_row_btns = NULL;
static lv_obj_t *s_btn_install = NULL;
static lv_obj_t *s_lbl_install = NULL;
static lv_obj_t *s_btn_retry = NULL;
static lv_obj_t *s_lbl_retry = NULL;
static lv_obj_t *s_btn_wifi = NULL;

static char s_cache_main[128] = {0};
static char s_cache_sub[96] = {0};
static char s_cache_install[32] = {0};
static char s_cache_retry[32] = {0};

static void set_lbl_cached(lv_obj_t *lbl, char *cache, size_t sz, const char *txt)
{
    if (lbl == NULL || txt == NULL) {
        return;
    }
    if (strcmp(cache, txt) != 0) {
        snprintf(cache, sz, "%s", txt);
        lv_label_set_text(lbl, cache);
    }
}

static uint32_t screen_now_ms(void)
{
#if defined(PC_SIMULATOR)
    return (uint32_t)lv_tick_get();
#else
    return (uint32_t)(esp_timer_get_time() / 1000LL);
#endif
}

static void pre_switch_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED || s_syncing_sw) {
        return;
    }
    if (ota_github_is_busy()) {
        return;
    }
    bool checked = lv_obj_has_state(s_sw_pre, LV_STATE_CHECKED);
    if (checked == s_include_pre) {
        return;
    }
    s_include_pre = checked;
    ESP_LOGI(TAG, "Include prereleases -> %d", (int)s_include_pre);
    (void)ota_github_start_check(s_include_pre);
}

static void install_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ESP_LOGI(TAG, "User confirmed GitHub OTA install");
    (void)ota_github_start_install();
}

static void retry_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    ESP_LOGI(TAG, "Re-checking GitHub releases (pre=%d)", (int)s_include_pre);
    (void)ota_github_start_check(s_include_pre);
}

static void wifi_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_cbs.on_open_wifi_config != NULL) {
        s_cbs.on_open_wifi_config();
    }
}

static lv_obj_t *make_action_btn(lv_obj_t *parent,
                                 int32_t w,
                                 int32_t h,
                                 lv_color_t bg,
                                 const char *text,
                                 lv_event_cb_t cb,
                                 lv_obj_t **out_lbl)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, bg, 0);
    lv_obj_set_style_radius(btn, 6, 0);
    lv_obj_set_style_pad_hor(btn, 6, 0);
    lv_obj_set_style_pad_ver(btn, 2, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_make(255, 255, 255), 0);
    lv_obj_center(lbl);
    if (out_lbl != NULL) {
        *out_lbl = lbl;
    }
    return btn;
}

static void update_ui(lv_timer_t *t)
{
    (void)t;
#if defined(PC_SIMULATOR)
    ota_service_tick(screen_now_ms());
#else
    (void)screen_now_ms();
#endif

    ota_gh_status_t st;
    ota_github_get_status(&st);

    bool busy = (st.state == OTA_GH_STATE_DOWNLOADING || st.state == OTA_GH_STATE_SUCCESS);
    bool checking = (st.state == OTA_GH_STATE_CONNECTING_WIFI || st.state == OTA_GH_STATE_CHECKING);

    if (s_row_pre != NULL) {
        lv_obj_set_hidden(s_row_pre, busy);
    }
    if (s_sw_pre != NULL) {
        s_syncing_sw = true;
        if (s_include_pre) {
            lv_obj_add_state(s_sw_pre, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(s_sw_pre, LV_STATE_CHECKED);
        }
        s_syncing_sw = false;
    }

    if (s_bar != NULL) {
        lv_obj_set_hidden(s_bar, !busy);
        if (busy) {
            lv_bar_set_value(s_bar, (st.state == OTA_GH_STATE_SUCCESS) ? 100 : st.progress_pct, LV_ANIM_OFF);
        }
    }

    if (s_row_btns != NULL) {
        lv_obj_set_hidden(s_row_btns, busy || checking);
    }

    char main_buf[128];
    char sub_buf[96];

    switch (st.state) {
        case OTA_GH_STATE_CONNECTING_WIFI:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(240, 240, 240), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), "Conectando ao Wi-Fi...");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Usando redes salvas");
            break;

        case OTA_GH_STATE_CHECKING:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(240, 240, 240), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), "Consultando GitHub...");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub),
                           s_include_pre ? "Buscando estável ou pré" : "Buscando última estável");
            break;

        case OTA_GH_STATE_READY: {
            float mb = (float)st.release.asset_size / (1024.0f * 1024.0f);
            const char *cur = (st.current_version[0] != '\0') ? st.current_version : "?";
            const char *pre_tag = st.release.is_prerelease ? " [pré]" : "";
            if (s_narrow) {
                snprintf(main_buf, sizeof(main_buf), "Atual: %s\nGitHub: %s%s\n%.2f MB",
                         cur, st.release.tag_name, pre_tag, (double)mb);
            } else {
                snprintf(main_buf, sizeof(main_buf), "%s  ->  %s%s (%.2f MB)",
                         cur, st.release.tag_name, pre_tag, (double)mb);
            }
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(245, 245, 250), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), main_buf);

            if (st.version_cmp > 0) {
                lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(0, 184, 101), 0);
                set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Nova atualização disponível");
                lv_obj_set_style_bg_color(s_btn_install, lv_color_make(0, 168, 89), 0);
                set_lbl_cached(s_lbl_install, s_cache_install, sizeof(s_cache_install), "Instalar");
            } else if (st.version_cmp == 0) {
                lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(255, 200, 0), 0);
                set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Sistema atualizado");
                lv_obj_set_style_bg_color(s_btn_install, lv_color_make(0, 86, 165), 0);
                set_lbl_cached(s_lbl_install, s_cache_install, sizeof(s_cache_install), "Reinstalar");
            } else {
                lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(255, 200, 0), 0);
                set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Versão local mais recente");
                lv_obj_set_style_bg_color(s_btn_install, lv_color_make(0, 86, 165), 0);
                set_lbl_cached(s_lbl_install, s_cache_install, sizeof(s_cache_install), "Reinstalar");
            }
            set_lbl_cached(s_lbl_retry, s_cache_retry, sizeof(s_cache_retry), "Verificar");
            lv_obj_set_hidden(s_btn_install, false);
            lv_obj_set_hidden(s_btn_retry, false);
            lv_obj_set_hidden(s_btn_wifi, true);
            break;
        }

        case OTA_GH_STATE_DOWNLOADING:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(255, 160, 0), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main),
                           st.message[0] != '\0' ? st.message : "Gravando firmware... Não desligue!");
            snprintf(sub_buf, sizeof(sub_buf), "%u%% (%u / %u KB)",
                     (unsigned)st.progress_pct,
                     (unsigned)(st.bytes_written / 1024U),
                     (unsigned)(st.total_bytes / 1024U));
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), sub_buf);
            break;

        case OTA_GH_STATE_SUCCESS:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(0, 184, 101), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), "Concluído! Reiniciando...");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "100%");
            break;

        case OTA_GH_STATE_NO_WIFI:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(255, 200, 0), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), "Sem rede Wi-Fi conectada");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Configure uma rede salva");
            set_lbl_cached(s_lbl_retry, s_cache_retry, sizeof(s_cache_retry),
                           s_narrow ? "Tentar" : "Tentar novamente");
            lv_obj_set_hidden(s_btn_install, true);
            lv_obj_set_hidden(s_btn_retry, false);
            lv_obj_set_hidden(s_btn_wifi, false);
            break;

        case OTA_GH_STATE_ERROR:
            lv_obj_set_style_text_color(s_lbl_main, lv_color_make(230, 60, 60), 0);
            lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main),
                           st.message[0] != '\0' ? st.message : "Erro ao verificar release");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "Toque para tentar novamente");
            set_lbl_cached(s_lbl_retry, s_cache_retry, sizeof(s_cache_retry),
                           s_narrow ? "Tentar" : "Tentar novamente");
            lv_obj_set_hidden(s_btn_install, true);
            lv_obj_set_hidden(s_btn_retry, false);
            lv_obj_set_hidden(s_btn_wifi, true);
            break;

        default:
            set_lbl_cached(s_lbl_main, s_cache_main, sizeof(s_cache_main), "Preparando...");
            set_lbl_cached(s_lbl_sub, s_cache_sub, sizeof(s_cache_sub), "");
            break;
    }
}

void github_ota_screen_init(lv_obj_t *parent, const github_ota_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    github_ota_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (github_ota_screen_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    int32_t body_h = shell_ui_get_subscreen_body_height();
    s_narrow = (dw < 240);
    int32_t card_w = s_narrow ? (dw - 10) : 304;
    int32_t card_h = body_h - 10;
    int32_t inner_w = card_w - 16;

    s_cache_main[0] = s_cache_sub[0] = '\0';
    s_cache_install[0] = s_cache_retry[0] = '\0';

    s_card = lv_obj_create(parent);
    lv_obj_set_size(s_card, card_w, card_h);
    lv_obj_align(s_card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_card, lv_color_hex(ui_theme_get_active()->list_bg), 0);
    lv_obj_set_style_border_color(s_card, lv_color_hex(ui_theme_get_active()->list_border), 0);
    lv_obj_set_style_border_width(s_card, 1, 0);
    lv_obj_set_style_radius(s_card, 8, 0);
    lv_obj_set_style_pad_hor(s_card, 8, 0);
    lv_obj_set_style_pad_ver(s_card, s_narrow ? 8 : 6, 0);
    lv_obj_set_scrollable(s_card, false);
    lv_obj_set_flex_flow(s_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_card, s_narrow ? 8 : 4, 0);

    /* Linha superior: toggle de pre-lancamentos (-beta/-rc) com linha inteira clicavel */
    s_row_pre = lv_button_create(s_card);
    lv_obj_set_size(s_row_pre, inner_w, s_narrow ? 34 : 28);
    lv_obj_set_style_bg_color(s_row_pre, lv_color_hex(ui_theme_get_active()->item_bg), 0);
    lv_obj_set_style_border_width(s_row_pre, 0, 0);
    lv_obj_set_style_radius(s_row_pre, 6, 0);
    lv_obj_set_style_shadow_width(s_row_pre, 0, 0);
    lv_obj_set_style_pad_hor(s_row_pre, 8, 0);
    lv_obj_set_style_pad_ver(s_row_pre, 2, 0);
    lv_obj_set_flex_flow(s_row_pre, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_row_pre, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl_pre = lv_label_create(s_row_pre);
    lv_label_set_text(lbl_pre, s_narrow ? "Pré-lançamentos" : "Incluir pré-lançamentos");
    lv_obj_set_style_text_font(lbl_pre, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl_pre, lv_color_hex(ui_theme_get_active()->text_primary), 0);

    s_sw_pre = lv_switch_create(s_row_pre);
    lv_obj_set_size(s_sw_pre, 38, 20);
    if (s_include_pre) {
        lv_obj_add_state(s_sw_pre, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(s_sw_pre, pre_switch_cb, LV_EVENT_VALUE_CHANGED, NULL);
    ui_flex_list_bind_switch_row(s_row_pre, s_sw_pre);

    /* Bloco central: versoes / status / progresso */
    lv_obj_t *mid = lv_obj_create(s_card);
    lv_obj_set_width(mid, inner_w);
    lv_obj_set_height(mid, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(mid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(mid, 0, 0);
    lv_obj_set_style_pad_all(mid, 0, 0);
    lv_obj_set_scrollable(mid, false);
    lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(mid, s_narrow ? 6 : 4, 0);

    s_lbl_main = lv_label_create(mid);
    lv_obj_set_width(s_lbl_main, inner_w);
    lv_label_set_long_mode(s_lbl_main, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_lbl_main, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_main, s_narrow ? &ui_font_12 : &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lbl_main, lv_color_make(240, 240, 240), 0);

    s_bar = lv_bar_create(mid);
    lv_obj_set_size(s_bar, s_narrow ? (inner_w - 8) : 250, 14);
    lv_bar_set_range(s_bar, 0, 100);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_bar, lv_color_make(35, 35, 48), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_bar, lv_color_make(0, 168, 89), LV_PART_INDICATOR);
    lv_obj_set_hidden(s_bar, true);

    s_lbl_sub = lv_label_create(mid);
    lv_obj_set_width(s_lbl_sub, inner_w);
    lv_label_set_long_mode(s_lbl_sub, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_lbl_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_sub, s_narrow ? &ui_font_10 : &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lbl_sub, lv_color_make(180, 190, 220), 0);

    /* Linha inferior: botoes de acao adaptativos */
    s_row_btns = lv_obj_create(s_card);
    lv_obj_set_width(s_row_btns, inner_w);
    lv_obj_set_height(s_row_btns, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(s_row_btns, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_row_btns, 0, 0);
    lv_obj_set_style_pad_all(s_row_btns, 0, 0);
    lv_obj_set_scrollable(s_row_btns, false);
    lv_obj_set_flex_flow(s_row_btns, s_narrow ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_row_btns, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_row_btns, 8, 0);
    lv_obj_set_style_pad_row(s_row_btns, 6, 0);

    int32_t btn_w = s_narrow ? (inner_w - 4) : 132;
    int32_t btn_h = s_narrow ? 34 : 32;
    s_btn_install = make_action_btn(s_row_btns, btn_w, btn_h, lv_color_make(0, 168, 89),
                                    "Instalar", install_btn_cb, &s_lbl_install);
    s_btn_retry = make_action_btn(s_row_btns, btn_w, btn_h, lv_color_make(60, 68, 88),
                                  "Verificar", retry_btn_cb, &s_lbl_retry);
    s_btn_wifi = make_action_btn(s_row_btns, btn_w, btn_h, lv_color_make(0, 86, 165),
                                 "Configurar Wi-Fi", wifi_btn_cb, NULL);
    lv_obj_set_hidden(s_btn_install, true);
    lv_obj_set_hidden(s_btn_retry, true);
    lv_obj_set_hidden(s_btn_wifi, true);

    ota_gh_status_t cur;
    ota_github_get_status(&cur);
    if (cur.state == OTA_GH_STATE_IDLE ||
        cur.state == OTA_GH_STATE_NO_WIFI ||
        cur.state == OTA_GH_STATE_ERROR) {
        (void)ota_github_start_check(s_include_pre);
    }

    update_ui(NULL);
    s_timer = lv_timer_create(update_ui, 250, NULL);
}

void github_ota_screen_deinit(void)
{
    if (s_timer != NULL) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    if (!ota_github_is_busy()) {
        ota_github_stop();
    }
    s_card = NULL;
    s_row_pre = NULL;
    s_sw_pre = NULL;
    s_lbl_main = NULL;
    s_lbl_sub = NULL;
    s_bar = NULL;
    s_row_btns = NULL;
    s_btn_install = NULL;
    s_lbl_install = NULL;
    s_btn_retry = NULL;
    s_lbl_retry = NULL;
    s_btn_wifi = NULL;
}

#else
void github_ota_screen_init(lv_obj_t *parent, const github_ota_screen_callbacks_t *cbs)
{
    (void)parent;
    (void)cbs;
}
void github_ota_screen_deinit(void) {}
#endif
