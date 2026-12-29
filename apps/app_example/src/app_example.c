#include "app_example.h"
#include "ui_flex_list.h"
#include "ui_fonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "ui_fonts.h"

static const char *TAG = "app_example";

typedef struct {
    const app_runtime_api_t *api;
    uint32_t counter;
    uint32_t step;
    bool keep_screen_on;
    lv_timer_t *tick_timer;
    lv_obj_t *lbl_counter;
    lv_obj_t *lbl_step;
    lv_obj_t *lbl_keep_state;
    lv_obj_t *lbl_cfg_step;
} app_example_ctx_t;

static app_example_ctx_t *s_ctx = NULL;

#ifndef HOST_TESTING
static void refresh_labels(void)
{
    if (s_ctx == NULL) {
        return;
    }
    char buf[32];
    if (s_ctx->lbl_counter != NULL) {
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)s_ctx->counter);
        const char *cur = lv_label_get_text(s_ctx->lbl_counter);
        if (cur == NULL || strcmp(cur, buf) != 0) {
            lv_label_set_text(s_ctx->lbl_counter, buf);
        }
    }
    if (s_ctx->lbl_step != NULL) {
        snprintf(buf, sizeof(buf), "Passo: +%lu / s", (unsigned long)s_ctx->step);
        const char *cur = lv_label_get_text(s_ctx->lbl_step);
        if (cur == NULL || strcmp(cur, buf) != 0) {
            lv_label_set_text(s_ctx->lbl_step, buf);
        }
    }
    if (s_ctx->lbl_keep_state != NULL) {
        const char *txt = s_ctx->keep_screen_on ? "Tela sempre ativa: SIM" : "Tela sempre ativa: NAO";
        const char *cur = lv_label_get_text(s_ctx->lbl_keep_state);
        if (cur == NULL || strcmp(cur, txt) != 0) {
            lv_label_set_text(s_ctx->lbl_keep_state, txt);
        }
    }
    if (s_ctx->lbl_cfg_step != NULL) {
        snprintf(buf, sizeof(buf), "Passo atual: +%lu", (unsigned long)s_ctx->step);
        const char *cur = lv_label_get_text(s_ctx->lbl_cfg_step);
        if (cur == NULL || strcmp(cur, buf) != 0) {
            lv_label_set_text(s_ctx->lbl_cfg_step, buf);
        }
    }
}

static void tick_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_ctx != NULL) {
        s_ctx->counter += s_ctx->step;
        refresh_labels();
    }
}

static void inc_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_ctx != NULL) {
        s_ctx->counter += s_ctx->step;
        refresh_labels();
    }
}

static void reset_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_ctx != NULL) {
        s_ctx->counter = 0;
        refresh_labels();
    }
}

static void keep_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED && s_ctx != NULL) {
        lv_obj_t *sw = lv_event_get_target_obj(e);
        s_ctx->keep_screen_on = lv_obj_has_state(sw, LV_STATE_CHECKED);
        refresh_labels();
    }
}

static void step_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_ctx != NULL) {
        uint32_t new_step = (uint32_t)(intptr_t)lv_event_get_user_data(e);
        s_ctx->step = new_step;
        refresh_labels();
    }
}
#endif

static bool ex_start(const app_runtime_api_t *api)
{
    if (s_ctx != NULL) {
        return true;
    }
    s_ctx = calloc(1, sizeof(app_example_ctx_t));
    if (s_ctx == NULL) {
        ESP_LOGE(TAG, "Out of memory allocating app_example context");
        return false;
    }
    s_ctx->api = api;
    s_ctx->counter = 0;
    s_ctx->step = 1;
    s_ctx->keep_screen_on = false;
#ifndef HOST_TESTING
    s_ctx->tick_timer = lv_timer_create(tick_timer_cb, 1000, NULL);
#endif
    ESP_LOGI(TAG, "app_example started (ctx=%u B)", (unsigned)sizeof(app_example_ctx_t));
    return true;
}

static void ex_stop(void)
{
    if (s_ctx == NULL) {
        return;
    }
#ifndef HOST_TESTING
    if (s_ctx->tick_timer != NULL) {
        lv_timer_del(s_ctx->tick_timer);
        s_ctx->tick_timer = NULL;
    }
#endif
    free(s_ctx);
    s_ctx = NULL;
    ESP_LOGI(TAG, "app_example stopped and freed");
}

static void ex_create_page(uint8_t page_index, lv_obj_t *parent)
{
#ifndef HOST_TESTING
    if (s_ctx == NULL || parent == NULL) {
        return;
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    bool narrow = (dw < 240);

    if (page_index == 0) {
        lv_obj_t *badge = lv_label_create(parent);
        lv_label_set_text(badge, "EXEMPLO  |  PAG 1/2");
        lv_obj_set_style_text_font(badge, &ui_font_10, 0);
        lv_obj_set_style_text_color(badge, lv_color_make(120, 140, 160), 0);
        lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, narrow ? 14 : 8);

        s_ctx->lbl_counter = lv_label_create(parent);
        lv_label_set_text_fmt(s_ctx->lbl_counter, "%lu", (unsigned long)s_ctx->counter);
        lv_obj_set_style_text_font(s_ctx->lbl_counter, &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_color(s_ctx->lbl_counter, lv_color_make(0, 198, 110), 0);
        lv_obj_align(s_ctx->lbl_counter, LV_ALIGN_CENTER, 0, narrow ? -26 : -6);

        s_ctx->lbl_step = lv_label_create(parent);
        lv_obj_set_style_text_font(s_ctx->lbl_step, &ui_font_12, 0);
        lv_obj_set_style_text_color(s_ctx->lbl_step, lv_color_make(180, 190, 210), 0);
        lv_obj_align(s_ctx->lbl_step, LV_ALIGN_CENTER, 0, narrow ? 16 : 28);

        lv_obj_t *btn_row = lv_obj_create(parent);
        lv_obj_set_size(btn_row, narrow ? (dw - 16) : 220, 34);
        lv_obj_align(btn_row, LV_ALIGN_BOTTOM_MID, 0, narrow ? -24 : -10);
        lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(btn_row, 0, 0);
        lv_obj_set_style_pad_all(btn_row, 0, 0);
        lv_obj_set_style_pad_column(btn_row, narrow ? 8 : 12, 0);
        lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(btn_row, false);

        lv_obj_t *btn_rst = lv_button_create(btn_row);
        lv_obj_set_size(btn_rst, narrow ? 70 : 92, 28);
        lv_obj_set_style_bg_color(btn_rst, lv_color_make(55, 58, 72), 0);
        lv_obj_set_style_radius(btn_rst, 8, 0);
        lv_obj_add_event_cb(btn_rst, reset_btn_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *lbl_rst = lv_label_create(btn_rst);
        lv_label_set_text(lbl_rst, "Zerar");
        lv_obj_set_style_text_font(lbl_rst, &ui_font_12, 0);
        lv_obj_center(lbl_rst);

        lv_obj_t *btn_inc = lv_button_create(btn_row);
        lv_obj_set_size(btn_inc, narrow ? 70 : 92, 28);
        lv_obj_set_style_bg_color(btn_inc, lv_color_make(0, 128, 72), 0);
        lv_obj_set_style_radius(btn_inc, 8, 0);
        lv_obj_add_event_cb(btn_inc, inc_btn_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *lbl_inc = lv_label_create(btn_inc);
        lv_label_set_text(lbl_inc, "+Passo");
        lv_obj_set_style_text_font(lbl_inc, &ui_font_12, 0);
        lv_obj_center(lbl_inc);

        refresh_labels();
    } else if (page_index == 1) {
        int32_t panel_w = narrow ? (dw - 16) : 280;
        lv_obj_t *badge = lv_label_create(parent);
        lv_label_set_text(badge, "STATUS  |  PAG 2/2");
        lv_obj_set_style_text_font(badge, &ui_font_10, 0);
        lv_obj_set_style_text_color(badge, lv_color_make(120, 140, 160), 0);
        lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, narrow ? 14 : 10);

        lv_obj_t *panel = lv_button_create(parent);
        lv_obj_set_size(panel, panel_w, narrow ? 180 : 108);
        lv_obj_align(panel, LV_ALIGN_CENTER, 0, 6);
        lv_obj_set_style_bg_color(panel, lv_color_make(22, 22, 30), 0);
        lv_obj_set_style_bg_color(panel, lv_color_make(32, 34, 46), LV_STATE_PRESSED);
        lv_obj_set_style_border_color(panel, lv_color_make(45, 47, 60), 0);
        lv_obj_set_style_border_width(panel, 1, 0);
        lv_obj_set_style_shadow_width(panel, 0, 0);
        lv_obj_set_style_radius(panel, 10, 0);
        lv_obj_set_style_pad_hor(panel, 8, 0);
        lv_obj_set_style_pad_ver(panel, 8, 0);
        lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(panel, narrow ? 14 : 10, 0);
        lv_obj_set_scrollable(panel, false);

        s_ctx->lbl_keep_state = lv_label_create(panel);
        lv_obj_set_width(s_ctx->lbl_keep_state, panel_w - 16);
        lv_obj_set_style_text_align(s_ctx->lbl_keep_state, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(s_ctx->lbl_keep_state, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_font(s_ctx->lbl_keep_state, narrow ? &ui_font_12 : &ui_font_14, 0);
        lv_obj_set_style_text_color(s_ctx->lbl_keep_state, lv_color_make(240, 240, 240), 0);

        lv_obj_t *sw = lv_switch_create(panel);
        if (s_ctx->keep_screen_on) {
            lv_obj_add_state(sw, LV_STATE_CHECKED);
        }
        lv_obj_add_event_cb(sw, keep_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
        ui_flex_list_bind_switch_row(panel, sw);

        lv_obj_t *hint = lv_label_create(panel);
        lv_label_set_text(hint,
                          narrow ? "Deslize <- para\nSystem Info / Config."
                                 : "Deslize <- para System Info / Config.");
        lv_obj_set_width(hint, panel_w - 16);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_font(hint, &ui_font_10, 0);
        lv_obj_set_style_text_color(hint, lv_color_make(160, 170, 190), 0);

        refresh_labels();
    }
#else
    (void)page_index; (void)parent;
#endif
}

static void ex_destroy_page(uint8_t page_index)
{
    if (s_ctx == NULL) {
        return;
    }
    if (page_index == 0) {
        s_ctx->lbl_counter = NULL;
        s_ctx->lbl_step = NULL;
    } else if (page_index == 1) {
        s_ctx->lbl_keep_state = NULL;
    }
}

static void ex_open_settings(lv_obj_t *parent)
{
#ifndef HOST_TESTING
    if (s_ctx == NULL || parent == NULL) {
        return;
    }
    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) dw = 320;
    bool narrow = (dw < 240);
    int32_t wrap_w = narrow ? (dw - 16) : 296;

    lv_obj_t *wrap = lv_obj_create(parent);
    lv_obj_set_size(wrap, wrap_w, narrow ? 220 : 122);
    lv_obj_center(wrap);
    lv_obj_set_style_bg_color(wrap, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(wrap, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(wrap, 1, 0);
    lv_obj_set_style_radius(wrap, 8, 0);
    lv_obj_set_style_pad_hor(wrap, 8, 0);
    lv_obj_set_style_pad_ver(wrap, 8, 0);
    lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(wrap, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(wrap, narrow ? 16 : 10, 0);
    lv_obj_set_scrollable(wrap, false);

    s_ctx->lbl_cfg_step = lv_label_create(wrap);
    lv_obj_set_width(s_ctx->lbl_cfg_step, wrap_w - 16);
    lv_obj_set_style_text_align(s_ctx->lbl_cfg_step, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_ctx->lbl_cfg_step, narrow ? &ui_font_12 : &ui_font_14, 0);
    lv_obj_set_style_text_color(s_ctx->lbl_cfg_step, lv_color_make(240, 240, 240), 0);

    lv_obj_t *row = lv_obj_create(wrap);
    lv_obj_set_size(row, narrow ? (dw - 28) : 260, 34);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, narrow ? 6 : 10, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);

    const uint32_t steps[3] = {1, 5, 10};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_button_create(row);
        lv_obj_set_size(b, narrow ? 42 : 68, 28);
        lv_obj_set_style_bg_color(b, lv_color_make(0, 86, 165), 0);
        lv_obj_add_event_cb(b, step_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)steps[i]);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text_fmt(l, "+%lu", (unsigned long)steps[i]);
        lv_obj_set_style_text_font(l, &ui_font_12, 0);
        lv_obj_center(l);
    }

    lv_obj_t *rst = lv_button_create(wrap);
    lv_obj_set_size(rst, narrow ? (dw - 36) : 160, 28);
    lv_obj_set_style_bg_color(rst, lv_color_make(160, 40, 40), 0);
    lv_obj_add_event_cb(rst, reset_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rl = lv_label_create(rst);
    lv_label_set_text(rl, "Zerar Contador");
    lv_obj_set_style_text_font(rl, &ui_font_12, 0);
    lv_obj_center(rl);

    refresh_labels();
#else
    (void)parent;
#endif
}

static void ex_close_settings(void)
{
    if (s_ctx != NULL) {
        s_ctx->lbl_cfg_step = NULL;
    }
}

static bool ex_wants_keep_screen_on(void)
{
    return (s_ctx != NULL) ? s_ctx->keep_screen_on : false;
}

static void ex_periodic_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    if (s_ctx != NULL) {
        s_ctx->counter += s_ctx->step;
    }
}

static const app_desc_t s_desc = {
    .id = "app_example",
    .name = "Exemplo",
    .subtitle = "Contador",
    .icon_symbol = LV_SYMBOL_PLAY,
    .accent_color_hex = 0x8B5CF6,
    .page_count = 2,
    .on_start = ex_start,
    .on_stop = ex_stop,
    .on_create_page = ex_create_page,
    .on_destroy_page = ex_destroy_page,
    .on_open_settings = ex_open_settings,
    .on_close_settings = ex_close_settings,
    .wants_keep_screen_on = ex_wants_keep_screen_on,
    .on_periodic_tick = ex_periodic_tick,
};

const app_desc_t *app_example_get_desc(void)
{
    return &s_desc;
}

uint32_t app_example_get_counter(void)
{
    return (s_ctx != NULL) ? s_ctx->counter : 0;
}

uint32_t app_example_get_step(void)
{
    return (s_ctx != NULL) ? s_ctx->step : 0;
}

bool app_example_is_running(void)
{
    return (s_ctx != NULL);
}
