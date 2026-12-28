#include "rotation_screen.h"
#include "ui_flex_list.h"

#include <stdio.h>
#include "esp_log.h"

static const char *TAG = "rotation_screen";

#ifndef HOST_TESTING

static rotation_screen_callbacks_t s_cbs = {0};
static lv_obj_t *s_auto_sw = NULL;
static lv_obj_t *s_rot_val_lbl = NULL;

static void update_rotation_label(void)
{
    if (s_rot_val_lbl == NULL) {
        return;
    }
    uint16_t rot = (s_cbs.get_rotation != NULL) ? s_cbs.get_rotation() : 90U;
    char buf[16];
    snprintf(buf, sizeof(buf), "%u°", (unsigned)rot);
    lv_label_set_text(s_rot_val_lbl, buf);
}

static void sync_auto_switch(void)
{
    if (s_auto_sw == NULL) {
        return;
    }
    bool en = (s_cbs.get_auto_rotation != NULL) ? s_cbs.get_auto_rotation() : false;
    if (en) {
        lv_obj_add_state(s_auto_sw, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(s_auto_sw, LV_STATE_CHECKED);
    }
}

static void auto_rot_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (s_cbs.set_auto_rotation != NULL) {
        s_cbs.set_auto_rotation(en);
    }
    ESP_LOGI(TAG, "Auto-rotation -> %s", en ? "ON" : "OFF");
}

static void rot_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_cbs.on_toggle_rotation != NULL) {
        uint16_t next = s_cbs.on_toggle_rotation();
        ESP_LOGI(TAG, "Display rotated manually to %u deg", (unsigned)next);
    }
    sync_auto_switch();
    update_rotation_label();
}

void rotation_screen_init(lv_obj_t *parent, const rotation_screen_callbacks_t *cbs)
{
    if (parent == NULL) {
        return;
    }
    rotation_screen_deinit();
    if (cbs != NULL) {
        s_cbs = *cbs;
    } else {
        s_cbs = (rotation_screen_callbacks_t){0};
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;
    int32_t body_h = dh - 30;
    bool narrow = (dw < 240);
    bool has_sensor = (s_cbs.has_sensor != NULL) ? s_cbs.has_sensor() : false;

    lv_obj_t *list = ui_flex_list_create(parent);
    lv_obj_set_size(list, narrow ? (dw - 8) : 304, narrow ? (body_h - 36) : 104);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_bg_color(list, lv_color_make(22, 22, 30), 0);
    lv_obj_set_style_border_color(list, lv_color_make(45, 47, 60), 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_radius(list, 6, 0);
    lv_obj_set_style_pad_all(list, 4, 0);

    if (has_sensor) {
        lv_obj_t *row_auto = lv_obj_create(list);
        lv_obj_set_size(row_auto, lv_pct(100), narrow ? 34 : 38);
        lv_obj_set_style_bg_color(row_auto, lv_color_make(35, 35, 48), 0);
        lv_obj_set_style_border_color(row_auto, lv_color_make(60, 60, 80), 0);
        lv_obj_set_style_border_width(row_auto, 1, 0);
        lv_obj_set_style_radius(row_auto, 6, 0);
        lv_obj_set_style_pad_hor(row_auto, narrow ? 6 : 8, 0);
        lv_obj_set_style_pad_ver(row_auto, 2, 0);
        lv_obj_set_flex_flow(row_auto, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_auto, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(row_auto, false);

        lv_obj_t *lbl = lv_label_create(row_auto);
        lv_label_set_text(lbl, narrow ? "Auto-rotacao" : "Rotacao automatica");
        lv_obj_set_style_text_font(lbl, narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lbl, lv_color_make(235, 238, 245), 0);

        s_auto_sw = lv_switch_create(row_auto);
        lv_obj_set_size(s_auto_sw, narrow ? 34 : 38, narrow ? 18 : 20);
        sync_auto_switch();
        lv_obj_add_event_cb(s_auto_sw, auto_rot_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
    }

    lv_obj_t *btn_rot = ui_flex_list_add_button(list, LV_SYMBOL_REFRESH, "Rotacionar Tela");
    if (narrow) {
        lv_obj_set_style_pad_hor(btn_rot, 6, 0);
        lv_obj_set_style_text_font(btn_rot, &lv_font_montserrat_10, 0);
    }
    lv_obj_set_flex_align(btn_rot, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_rot_val_lbl = lv_label_create(btn_rot);
    lv_obj_set_style_text_font(s_rot_val_lbl, narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_rot_val_lbl, lv_color_make(0, 180, 255), 0);
    update_rotation_label();
    lv_obj_add_event_cb(btn_rot, rot_btn_cb, LV_EVENT_CLICKED, NULL);

    if (!has_sensor) {
        lv_obj_t *note = lv_label_create(parent);
        lv_label_set_text(note, "Sensor de rotacao nao detectado");
        lv_obj_set_width(note, dw - 16);
        lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(note, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_font(note, narrow ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(note, lv_color_make(145, 152, 175), 0);
        lv_obj_align(note, LV_ALIGN_BOTTOM_MID, 0, -8);
    }
}

void rotation_screen_deinit(void)
{
    s_auto_sw = NULL;
    s_rot_val_lbl = NULL;
}

#else
void rotation_screen_init(lv_obj_t *parent, const rotation_screen_callbacks_t *cbs)
{
    (void)parent; (void)cbs;
}
void rotation_screen_deinit(void) {}
#endif
