#ifndef TRACKPAD_SCREENS_H
#define TRACKPAD_SCREENS_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "app_manager.h"
#include "ble_service.h"
#include "trackpad_storage.h"
#include "trackpad_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const app_runtime_api_t *api;
    trackpad_config_t cfg;
    trackpad_engine_t engine;
    ble_hid_mouse_state_t ble_state;
    uint8_t ble_addr[6];

    lv_obj_t *pad_card;
    lv_obj_t *touch_halo;
    lv_obj_t *touch_core;
    lv_obj_t *top_bar;
    lv_obj_t *bottom_bar;
    lv_obj_t *top_progress_line;
    lv_obj_t *bottom_progress_line;
    lv_obj_t *btn_exit;
    lv_obj_t *ble_dot;
    lv_obj_t *ble_lbl;
    lv_obj_t *btn_pin;
    lv_obj_t *btn_settings;
    lv_obj_t *btn_left;
    lv_obj_t *btn_middle;
    lv_obj_t *btn_right;
    lv_obj_t *hud_lbl;

    bool touch_active;
    int16_t touch_x;
    int16_t touch_y;
    int16_t prev_touch_x;
    int16_t prev_touch_y;
    bool two_finger_active;
    bool edge_scroll_active;
    bool prev_pinned_layout;
    ble_hid_mouse_state_t rendered_ble_state;
    bool rendered_pin_state;
    bool rendered_top_vis;
    bool rendered_bottom_vis;
    uint32_t last_halo_update_ms;
    bool rendered_touch_active;
    bool rendered_two_finger;
    bool rendered_edge_scroll;
    int16_t rendered_halo_x;
    int16_t rendered_halo_y;
    int32_t last_dx;
    int32_t last_dy;
    int32_t last_wheel;
    uint8_t last_buttons;
    char hud_cache[48];
    char ble_lbl_cache[24];

    lv_timer_t *timer;
    bool styles_inited;
    lv_style_t style_bar_btn;

    /* Tela de configuracoes */
    lv_obj_t *settings_list;
    lv_obj_t *lbl_orient_val;
    lv_obj_t *sw_pin;
    lv_obj_t *sl_sens;
    lv_obj_t *lbl_sens_val;
    lv_obj_t *sw_edge_scroll;
    lv_obj_t *sw_nat_scroll;
    lv_obj_t *sl_scroll_spd;
    lv_obj_t *lbl_scroll_spd_val;
    lv_obj_t *lbl_pair_status;
    lv_obj_t *confirm_msgbox;
} app_trackpad_ctx_t;

void trackpad_screen_create(app_trackpad_ctx_t *ctx, lv_obj_t *parent);
void trackpad_screen_destroy(app_trackpad_ctx_t *ctx);
void trackpad_screen_relayout(app_trackpad_ctx_t *ctx, int32_t disp_w, int32_t disp_h);
void trackpad_screen_sync_cfg(app_trackpad_ctx_t *ctx);

void trackpad_settings_create(app_trackpad_ctx_t *ctx, lv_obj_t *parent);
void trackpad_settings_destroy(app_trackpad_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* TRACKPAD_SCREENS_H */
