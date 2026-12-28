#ifndef TRACKPAD_ENGINE_H
#define TRACKPAD_ENGINE_H

#include <stdbool.h>
#include <stdint.h>
#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TRACKPAD_EDGE_ZONE_PX           24
#define TRACKPAD_EDGE_STILL_TOL_PX      10
#define TRACKPAD_EDGE_HOLD_MS           1500U
#define TRACKPAD_EDGE_PROGRESS_DELAY_MS 300U
#define TRACKPAD_BAR_ACTIVE_MS          2000U
#define TRACKPAD_TAP_MAX_MS             220U
#define TRACKPAD_TAP_MAX_MOVE_PX        10
#define TRACKPAD_DOUBLE_TAP_WINDOW_MS   300U
#define TRACKPAD_TWO_FINGER_TAP_MAX_MS  260U

#define TRACKPAD_BTN_LEFT               0x01U
#define TRACKPAD_BTN_RIGHT              0x02U
#define TRACKPAD_BTN_MIDDLE             0x04U

#define TRACKPAD_TOP_BAR_HEIGHT         28
#define TRACKPAD_BOTTOM_BAR_HEIGHT      30
#define TRACKPAD_EDGE_SCROLL_W_WIDE     28
#define TRACKPAD_EDGE_SCROLL_W_NARROW   24

typedef enum {
    TRACKPAD_EDGE_NONE = 0,
    TRACKPAD_EDGE_TOP,
    TRACKPAD_EDGE_BOTTOM
} trackpad_edge_t;

typedef struct {
    int32_t disp_w;
    int32_t disp_h;
    bool pin_bars;
    uint8_t cursor_sens_x10;
    bool natural_scroll;
    bool edge_scroll;
    uint8_t scroll_speed;
} trackpad_engine_cfg_t;

typedef struct {
    bool has_report;
    uint8_t buttons;
    int8_t dx;
    int8_t dy;
    int8_t wheel;

    bool top_bar_visible;
    bool bottom_bar_visible;
    float top_hold_progress;    /* 0.0..1.0 */
    float bottom_hold_progress; /* 0.0..1.0 */

    bool touch_active;
    int16_t touch_x;
    int16_t touch_y;
    int16_t prev_touch_x;
    int16_t prev_touch_y;
    bool two_finger_active;
    bool edge_scroll_active;
} trackpad_engine_out_t;

typedef struct {
    trackpad_engine_cfg_t cfg;

    /* Estado das barras (overlay 1.5s / 2.0s ou fixadas) */
    bool top_bar_active;
    bool bottom_bar_active;
    uint32_t top_bar_deadline_ms;
    uint32_t bottom_bar_deadline_ms;

    /* Botoes fisicos virtuais na barra inferior */
    uint8_t bar_buttons;
    uint8_t last_sent_buttons;
    uint8_t pulse_buttons;
    bool pulse_pending_release;

    /* Rastreamento 1 dedo */
    bool f1_down;
    bool f1_moved;
    bool f1_drag_lock;
    bool f1_suppressed_by_bar;
    bool f1_suppressed_by_two_finger;
    bool f1_edge_scroll;
    uint32_t f1_down_ms;
    int16_t f1_start_x;
    int16_t f1_start_y;
    int16_t f1_last_x;
    int16_t f1_last_y;
    float rem_x;
    float rem_y;

    /* Duplo-tap para arrastar */
    bool has_last_tap;
    uint32_t last_tap_up_ms;

    /* Hold de borda */
    trackpad_edge_t edge_hold;
    bool edge_hold_triggered;
    uint32_t edge_hold_start_ms;

    /* Rastreamento 2 dedos */
    bool f2_down;
    bool f2_moved;
    uint32_t f2_down_ms;
    int16_t f2_start_mid_x;
    int16_t f2_start_mid_y;
    int16_t f2_last_mid_y;
    float scroll_rem;

    /* Edge detect de clique direito simulado (PC) */
    bool prev_sim_rbutton;
} trackpad_engine_t;

void trackpad_engine_init(trackpad_engine_t *eng, const trackpad_engine_cfg_t *cfg);
int32_t trackpad_engine_edge_scroll_width(int32_t disp_w, bool enabled);
void trackpad_engine_update_cfg(trackpad_engine_t *eng, const trackpad_engine_cfg_t *cfg, uint32_t now_ms);
void trackpad_engine_notify_bar_interaction(trackpad_engine_t *eng, trackpad_edge_t bar, uint32_t now_ms);
void trackpad_engine_set_bar_button(trackpad_engine_t *eng, uint8_t btn_mask, bool pressed, uint32_t now_ms);
void trackpad_engine_step(trackpad_engine_t *eng,
                          const app_multitouch_state_t *mt,
                          uint32_t now_ms,
                          trackpad_engine_out_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TRACKPAD_ENGINE_H */
