#include "trackpad_engine.h"

#include <math.h>
#include <string.h>

static int32_t abs_i32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static int8_t clamp_i8(int32_t v)
{
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return (int8_t)v;
}

static int8_t take_whole_clamped(float *acc)
{
    int32_t whole = (int32_t)(*acc);
    if (whole > 127) whole = 127;
    if (whole < -127) whole = -127;
    *acc -= (float)whole;
    return (int8_t)whole;
}

static bool time_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return ((int32_t)(now_ms - deadline_ms) >= 0);
}

static void sanitize_cfg(trackpad_engine_cfg_t *cfg)
{
    if (cfg->disp_w < 64) cfg->disp_w = 320;
    if (cfg->disp_h < 64) cfg->disp_h = 172;
    if (cfg->cursor_sens_x10 < 5U) cfg->cursor_sens_x10 = 5U;
    if (cfg->cursor_sens_x10 > 30U) cfg->cursor_sens_x10 = 30U;
    if (cfg->scroll_speed < 1U) cfg->scroll_speed = 1U;
    if (cfg->scroll_speed > 5U) cfg->scroll_speed = 5U;
}

static bool is_point_on_active_bar(const trackpad_engine_t *eng, int16_t y)
{
    if (eng->cfg.pin_bars) {
        if (y < TRACKPAD_TOP_BAR_HEIGHT) {
            return true;
        }
        if (y >= (eng->cfg.disp_h - TRACKPAD_BOTTOM_BAR_HEIGHT)) {
            return true;
        }
        return false;
    }
    if (eng->top_bar_active && y < TRACKPAD_TOP_BAR_HEIGHT) {
        return true;
    }
    if (eng->bottom_bar_active && y >= (eng->cfg.disp_h - TRACKPAD_BOTTOM_BAR_HEIGHT)) {
        return true;
    }
    return false;
}

static trackpad_edge_t detect_edge(const trackpad_engine_t *eng, int16_t y)
{
    if (y < TRACKPAD_EDGE_ZONE_PX) {
        return TRACKPAD_EDGE_TOP;
    }
    if (y >= (eng->cfg.disp_h - TRACKPAD_EDGE_ZONE_PX)) {
        return TRACKPAD_EDGE_BOTTOM;
    }
    return TRACKPAD_EDGE_NONE;
}

static void apply_cursor_accel(const trackpad_engine_t *eng,
                               int16_t rdx,
                               int16_t rdy,
                               float *out_sx,
                               float *out_sy)
{
    float dist = sqrtf((float)((int32_t)rdx * rdx + (int32_t)rdy * rdy));
    float base_sens = (float)eng->cfg.cursor_sens_x10 / 10.0f;
    float accel = dist / 14.0f;
    if (accel > 1.4f) {
        accel = 1.4f;
    }
    float gain = base_sens * (1.0f + accel);
    *out_sx = (float)rdx * gain;
    *out_sy = (float)rdy * gain;
}

static int8_t scroll_scale_step(const trackpad_engine_t *eng, int8_t raw_wheel)
{
    if (raw_wheel == 0) {
        return 0;
    }
    int32_t val = (int32_t)raw_wheel * (int32_t)eng->cfg.scroll_speed;
    if (eng->cfg.natural_scroll) {
        val = -val;
    }
    return clamp_i8(val);
}

int32_t trackpad_engine_edge_scroll_width(int32_t disp_w, bool enabled)
{
    if (!enabled) {
        return 0;
    }
    return (disp_w < 240) ? TRACKPAD_EDGE_SCROLL_W_NARROW : TRACKPAD_EDGE_SCROLL_W_WIDE;
}

void trackpad_engine_init(trackpad_engine_t *eng, const trackpad_engine_cfg_t *cfg)
{
    if (eng == NULL) {
        return;
    }
    memset(eng, 0, sizeof(*eng));
    if (cfg != NULL) {
        eng->cfg = *cfg;
    } else {
        eng->cfg.disp_w = 320;
        eng->cfg.disp_h = 172;
        eng->cfg.cursor_sens_x10 = 15U;
        eng->cfg.natural_scroll = true;
        eng->cfg.edge_scroll = true;
        eng->cfg.scroll_speed = 3U;
    }
    sanitize_cfg(&eng->cfg);
}

void trackpad_engine_update_cfg(trackpad_engine_t *eng,
                                const trackpad_engine_cfg_t *cfg,
                                uint32_t now_ms)
{
    if (eng == NULL || cfg == NULL) {
        return;
    }
    bool was_pinned = eng->cfg.pin_bars;
    eng->cfg = *cfg;
    sanitize_cfg(&eng->cfg);

    if (was_pinned && !eng->cfg.pin_bars) {
        eng->top_bar_active = true;
        eng->bottom_bar_active = true;
        eng->top_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
        eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
    } else if (eng->cfg.pin_bars) {
        eng->edge_hold = TRACKPAD_EDGE_NONE;
        eng->edge_hold_triggered = false;
    }
}

void trackpad_engine_notify_bar_interaction(trackpad_engine_t *eng,
                                            trackpad_edge_t bar,
                                            uint32_t now_ms)
{
    if (eng == NULL || eng->cfg.pin_bars) {
        return;
    }
    if (bar == TRACKPAD_EDGE_TOP && eng->top_bar_active) {
        eng->top_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
    } else if (bar == TRACKPAD_EDGE_BOTTOM && eng->bottom_bar_active) {
        eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
    }
}

void trackpad_engine_set_bar_button(trackpad_engine_t *eng,
                                    uint8_t btn_mask,
                                    bool pressed,
                                    uint32_t now_ms)
{
    if (eng == NULL) {
        return;
    }
    uint8_t masked = (uint8_t)(btn_mask & 0x07U);
    if (pressed) {
        eng->bar_buttons |= masked;
    } else {
        eng->bar_buttons &= (uint8_t)(~masked);
    }
    if (!eng->cfg.pin_bars && eng->bottom_bar_active) {
        eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
    }
}

void trackpad_engine_step(trackpad_engine_t *eng,
                          const app_multitouch_state_t *mt,
                          uint32_t now_ms,
                          trackpad_engine_out_t *out)
{
    if (eng == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));

    uint8_t count = (mt != NULL) ? mt->count : 0U;
    if (count > 2U) {
        count = 2U;
    }

    int8_t dx = 0;
    int8_t dy = 0;
    int8_t wheel = 0;
    bool emit_pulse_now = false;

    /* Expiracao das barras temporarias (2s) */
    if (!eng->cfg.pin_bars) {
        if (eng->top_bar_active && time_reached(now_ms, eng->top_bar_deadline_ms)) {
            eng->top_bar_active = false;
        }
        if (eng->bottom_bar_active && eng->bar_buttons == 0U &&
            time_reached(now_ms, eng->bottom_bar_deadline_ms)) {
            eng->bottom_bar_active = false;
        }
    }

    /* Se um clique curto (pulse) estava ativo no frame anterior, libera neste frame */
    if (eng->pulse_pending_release) {
        eng->pulse_buttons = 0U;
        eng->pulse_pending_release = false;
    }

    /* Caso especial: segurar botao ESQ na barra inferior + arrastar 2o dedo na area do pad */
    if (eng->bar_buttons != 0U && count > 0U) {
        int pad_idx = -1;
        for (uint8_t i = 0; i < count; i++) {
            if (!is_point_on_active_bar(eng, mt->y[i])) {
                pad_idx = (int)i;
                break;
            }
        }
        if (pad_idx >= 0) {
            int16_t px = mt->x[pad_idx];
            int16_t py = mt->y[pad_idx];
            if (!eng->f1_down) {
                eng->f1_down = true;
                eng->f1_last_x = px;
                eng->f1_last_y = py;
                eng->f1_start_x = px;
                eng->f1_start_y = py;
                eng->f1_suppressed_by_bar = false;
                eng->f1_suppressed_by_two_finger = false;
                eng->edge_hold = TRACKPAD_EDGE_NONE;
                eng->edge_hold_triggered = false;
            } else {
                int16_t rdx = (int16_t)(px - eng->f1_last_x);
                int16_t rdy = (int16_t)(py - eng->f1_last_y);
                eng->f1_last_x = px;
                eng->f1_last_y = py;
                if (rdx != 0 || rdy != 0) {
                    float sx = 0.0f, sy = 0.0f;
                    apply_cursor_accel(eng, rdx, rdy, &sx, &sy);
                    eng->rem_x += sx;
                    eng->rem_y += sy;
                    dx = take_whole_clamped(&eng->rem_x);
                    dy = take_whole_clamped(&eng->rem_y);
                }
            }
            out->touch_active = true;
            out->touch_x = px;
            out->touch_y = py;
            out->prev_touch_x = eng->f1_start_x;
            out->prev_touch_y = eng->f1_start_y;
        } else {
            eng->f1_down = false;
        }
        eng->f2_down = false;
        if (!eng->cfg.pin_bars && eng->bottom_bar_active) {
            eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
        }
    } else if (count >= 2U) {
        /* Gesto nativo de 2 dedos: scroll vertical / tap = clique direito */
        int16_t mid_x = (int16_t)(((int32_t)mt->x[0] + (int32_t)mt->x[1]) / 2);
        int16_t mid_y = (int16_t)(((int32_t)mt->y[0] + (int32_t)mt->y[1]) / 2);

        eng->edge_hold = TRACKPAD_EDGE_NONE;
        eng->edge_hold_triggered = false;
        eng->f1_suppressed_by_two_finger = true;
        eng->f1_drag_lock = false;

        if (!eng->f2_down) {
            eng->f2_down = true;
            eng->f2_moved = false;
            eng->f2_down_ms = now_ms;
            eng->f2_start_mid_x = mid_x;
            eng->f2_start_mid_y = mid_y;
            eng->f2_last_mid_y = mid_y;
            eng->scroll_rem = 0.0f;
        } else {
            int32_t total_move = abs_i32(mid_x - eng->f2_start_mid_x) +
                                 abs_i32(mid_y - eng->f2_start_mid_y);
            if (total_move > TRACKPAD_TAP_MAX_MOVE_PX) {
                eng->f2_moved = true;
            }
            int16_t dy_mid = (int16_t)(mid_y - eng->f2_last_mid_y);
            eng->f2_last_mid_y = mid_y;
            if (dy_mid != 0) {
                /* Natural: arrastar dedos p/ cima (dy_mid < 0) rola pagina p/ baixo (wheel < 0) */
                float step_per_px = 0.08f * (float)eng->cfg.scroll_speed;
                float signed_dy = eng->cfg.natural_scroll ? (float)dy_mid : (float)(-dy_mid);
                eng->scroll_rem += signed_dy * step_per_px;
                wheel = take_whole_clamped(&eng->scroll_rem);
            }
        }
        out->touch_active = true;
        out->two_finger_active = true;
        out->touch_x = mid_x;
        out->touch_y = mid_y;
        out->prev_touch_x = eng->f2_start_mid_x;
        out->prev_touch_y = eng->f2_last_mid_y;
    } else {
        /* Transicao de soltura do gesto de 2 dedos */
        if (eng->f2_down) {
            uint32_t held_ms = now_ms - eng->f2_down_ms;
            if (!eng->f2_moved && held_ms <= TRACKPAD_TWO_FINGER_TAP_MAX_MS) {
                eng->pulse_buttons = TRACKPAD_BTN_RIGHT;
                eng->pulse_pending_release = true;
                emit_pulse_now = true;
            }
            eng->f2_down = false;
            eng->f2_moved = false;
            eng->scroll_rem = 0.0f;
        }

        if (count == 1U) {
            int16_t px = mt->x[0];
            int16_t py = mt->y[0];

            if (!eng->f1_down) {
                eng->f1_down = true;
                eng->f1_moved = false;
                eng->f1_down_ms = now_ms;
                eng->f1_start_x = px;
                eng->f1_start_y = py;
                eng->f1_last_x = px;
                eng->f1_last_y = py;
                eng->rem_x = 0.0f;
                eng->rem_y = 0.0f;
                eng->f1_suppressed_by_two_finger = false;
                eng->f1_edge_scroll = false;
                eng->f1_suppressed_by_bar = is_point_on_active_bar(eng, py);
                eng->edge_hold = TRACKPAD_EDGE_NONE;
                eng->edge_hold_triggered = false;

                if (!eng->f1_suppressed_by_bar) {
                    int32_t esw = trackpad_engine_edge_scroll_width(eng->cfg.disp_w, eng->cfg.edge_scroll);
                    if (esw > 0 && px >= (eng->cfg.disp_w - esw)) {
                        /* Faixa lateral direita: scroll com 1 dedo (ideal para paineis single-touch) */
                        eng->f1_edge_scroll = true;
                        eng->f1_drag_lock = false;
                        eng->has_last_tap = false;
                        eng->scroll_rem = 0.0f;
                    } else {
                        /* Duplo-tap + segurar/arrastar ativa drag-lock */
                        if (eng->has_last_tap &&
                            (uint32_t)(now_ms - eng->last_tap_up_ms) <= TRACKPAD_DOUBLE_TAP_WINDOW_MS) {
                            eng->f1_drag_lock = true;
                        } else {
                            eng->f1_drag_lock = false;
                        }
                        if (!eng->cfg.pin_bars) {
                            trackpad_edge_t edge = detect_edge(eng, py);
                            if ((edge == TRACKPAD_EDGE_TOP && !eng->top_bar_active) ||
                                (edge == TRACKPAD_EDGE_BOTTOM && !eng->bottom_bar_active)) {
                                eng->edge_hold = edge;
                                eng->edge_hold_start_ms = now_ms;
                            }
                        }
                    }
                } else if (!eng->cfg.pin_bars) {
                    if (py < TRACKPAD_TOP_BAR_HEIGHT && eng->top_bar_active) {
                        eng->top_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                    } else if (py >= (eng->cfg.disp_h - TRACKPAD_BOTTOM_BAR_HEIGHT) &&
                               eng->bottom_bar_active) {
                        eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                    }
                }
            } else if (!eng->f1_suppressed_by_bar && !eng->f1_suppressed_by_two_finger) {
                if (eng->f1_edge_scroll) {
                    int16_t dy_s = (int16_t)(py - eng->f1_last_y);
                    eng->f1_last_x = px;
                    eng->f1_last_y = py;
                    if (dy_s != 0) {
                        eng->f1_moved = true;
                        float step_per_px = 0.08f * (float)eng->cfg.scroll_speed;
                        float signed_dy = eng->cfg.natural_scroll ? (float)dy_s : (float)(-dy_s);
                        eng->scroll_rem += signed_dy * step_per_px;
                        wheel = take_whole_clamped(&eng->scroll_rem);
                    }
                } else {
                    int32_t max_d = abs_i32(px - eng->f1_start_x);
                    int32_t dy_from_start = abs_i32(py - eng->f1_start_y);
                    if (dy_from_start > max_d) {
                        max_d = dy_from_start;
                    }

                    if (eng->edge_hold != TRACKPAD_EDGE_NONE && !eng->edge_hold_triggered) {
                        if (max_d > TRACKPAD_EDGE_STILL_TOL_PX) {
                            /* Moveu > 10px antes de 1.5s: cancela hold e vira movimento normal */
                            eng->edge_hold = TRACKPAD_EDGE_NONE;
                            eng->f1_moved = true;
                        } else {
                            uint32_t held_ms = now_ms - eng->edge_hold_start_ms;
                            if (held_ms >= TRACKPAD_EDGE_HOLD_MS) {
                                if (eng->edge_hold == TRACKPAD_EDGE_TOP) {
                                    eng->top_bar_active = true;
                                    eng->top_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                                } else {
                                    eng->bottom_bar_active = true;
                                    eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                                }
                                eng->edge_hold_triggered = true;
                                eng->f1_drag_lock = false;
                                eng->has_last_tap = false;
                            }
                        }
                    }

                    if (eng->edge_hold == TRACKPAD_EDGE_NONE) {
                        if (max_d > TRACKPAD_TAP_MAX_MOVE_PX) {
                            eng->f1_moved = true;
                        }
                        int16_t rdx = (int16_t)(px - eng->f1_last_x);
                        int16_t rdy = (int16_t)(py - eng->f1_last_y);
                        eng->f1_last_x = px;
                        eng->f1_last_y = py;
                        if (rdx != 0 || rdy != 0) {
                            float sx = 0.0f, sy = 0.0f;
                            apply_cursor_accel(eng, rdx, rdy, &sx, &sy);
                            eng->rem_x += sx;
                            eng->rem_y += sy;
                            dx = take_whole_clamped(&eng->rem_x);
                            dy = take_whole_clamped(&eng->rem_y);
                        }
                    } else {
                        /* Enquanto segura parado na borda, mantem referencia sem mover cursor */
                        eng->f1_last_x = px;
                        eng->f1_last_y = py;
                    }
                }
            }

            if (!eng->f1_suppressed_by_bar && !eng->f1_suppressed_by_two_finger &&
                !eng->edge_hold_triggered) {
                out->touch_active = true;
                out->edge_scroll_active = eng->f1_edge_scroll;
                out->touch_x = px;
                out->touch_y = py;
                out->prev_touch_x = eng->f1_start_x;
                out->prev_touch_y = eng->f1_start_y;
            }
        } else {
            /* count == 0: soltura de 1 dedo */
            if (eng->f1_down) {
                if (eng->edge_hold_triggered) {
                    /* Reinicia os 2s ao soltar apos revelar a barra */
                    if (eng->edge_hold == TRACKPAD_EDGE_TOP) {
                        eng->top_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                    } else if (eng->edge_hold == TRACKPAD_EDGE_BOTTOM) {
                        eng->bottom_bar_deadline_ms = now_ms + TRACKPAD_BAR_ACTIVE_MS;
                    }
                } else if (!eng->f1_suppressed_by_bar && !eng->f1_suppressed_by_two_finger &&
                           !eng->f1_edge_scroll) {
                    uint32_t held_ms = now_ms - eng->f1_down_ms;
                    if (!eng->f1_moved && held_ms <= TRACKPAD_TAP_MAX_MS) {
                        if (!eng->f1_drag_lock) {
                            eng->pulse_buttons = TRACKPAD_BTN_LEFT;
                            eng->pulse_pending_release = true;
                            emit_pulse_now = true;
                        }
                        eng->has_last_tap = true;
                        eng->last_tap_up_ms = now_ms;
                    } else {
                        eng->has_last_tap = false;
                    }
                }

                eng->f1_down = false;
                eng->f1_moved = false;
                eng->f1_drag_lock = false;
                eng->f1_suppressed_by_bar = false;
                eng->f1_suppressed_by_two_finger = false;
                eng->f1_edge_scroll = false;
                eng->edge_hold = TRACKPAD_EDGE_NONE;
                eng->edge_hold_triggered = false;
                eng->rem_x = 0.0f;
                eng->rem_y = 0.0f;
                eng->scroll_rem = 0.0f;
            }
        }
    }

    /* Entradas simuladas exclusivas do PC (roda / clique direito) */
    if (mt != NULL) {
        if (mt->sim_wheel != 0) {
            int32_t combined = (int32_t)wheel + (int32_t)scroll_scale_step(eng, mt->sim_wheel);
            wheel = clamp_i8(combined);
        }
        bool rbtn = mt->sim_rbutton;
        if (rbtn && !eng->prev_sim_rbutton) {
            eng->pulse_buttons |= TRACKPAD_BTN_RIGHT;
            eng->pulse_pending_release = true;
            emit_pulse_now = true;
        }
        eng->prev_sim_rbutton = rbtn;
    }

    /* Progresso discreto de hold de borda (0.3s -> 1.5s) */
    if (!eng->cfg.pin_bars && eng->edge_hold != TRACKPAD_EDGE_NONE && !eng->edge_hold_triggered) {
        uint32_t held_ms = now_ms - eng->edge_hold_start_ms;
        if (held_ms > TRACKPAD_EDGE_PROGRESS_DELAY_MS) {
            float p = (float)(held_ms - TRACKPAD_EDGE_PROGRESS_DELAY_MS) /
                      (float)(TRACKPAD_EDGE_HOLD_MS - TRACKPAD_EDGE_PROGRESS_DELAY_MS);
            if (p > 1.0f) p = 1.0f;
            if (p < 0.0f) p = 0.0f;
            if (eng->edge_hold == TRACKPAD_EDGE_TOP) {
                out->top_hold_progress = p;
            } else {
                out->bottom_hold_progress = p;
            }
        }
    }

    out->top_bar_visible = eng->cfg.pin_bars || eng->top_bar_active;
    out->bottom_bar_visible = eng->cfg.pin_bars || eng->bottom_bar_active;

    uint8_t buttons = eng->bar_buttons | eng->pulse_buttons;
    if (eng->f1_drag_lock) {
        buttons |= TRACKPAD_BTN_LEFT;
    }

    out->buttons = buttons;
    out->dx = dx;
    out->dy = dy;
    out->wheel = wheel;
    out->has_report = (dx != 0 || dy != 0 || wheel != 0 ||
                       buttons != eng->last_sent_buttons || emit_pulse_now);
    if (out->has_report) {
        eng->last_sent_buttons = buttons;
    }
}
