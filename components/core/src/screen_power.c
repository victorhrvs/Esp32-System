#include "screen_power.h"

#include <stddef.h>

bool screen_power_evaluate(uint32_t now_ms,
                           uint32_t last_activity_ms,
                           uint32_t timeout_ms,
                           bool keep_screen_on,
                           bool is_currently_on)
{
    if (keep_screen_on) {
        return true;
    }
    if (timeout_ms == 0U) {
        return is_currently_on;
    }
    int32_t delta = (int32_t)(now_ms - last_activity_ms);
    if (delta < 0) {
        return true;
    }
    if ((uint32_t)delta >= timeout_ms) {
        return false;
    }
    return true;
}

void screen_power_step(const screen_power_input_t *in, screen_power_output_t *out)
{
    if (out == NULL) {
        return;
    }
    if (in == NULL) {
        out->action = SCREEN_POWER_ACT_ON;
        out->target_brightness = 60U;
        return;
    }

    uint8_t full_b = in->configured_brightness;
    if (full_b < 1U) full_b = 1U;
    if (full_b > 100U) full_b = 100U;

    if (in->keep_screen_on || in->timeout_ms == 0U) {
        out->action = SCREEN_POWER_ACT_ON;
        out->target_brightness = full_b;
        return;
    }

    int32_t delta_s = (int32_t)(in->now_ms - in->last_activity_ms);
    if (delta_s < 0) {
        out->action = SCREEN_POWER_ACT_ON;
        out->target_brightness = full_b;
        return;
    }

    uint32_t delta = (uint32_t)delta_s;
    if (delta < in->timeout_ms) {
        uint32_t dim_lead = (in->timeout_ms <= 15000U)
                                ? SCREEN_POWER_DIM_SHORT_LEAD_MS
                                : SCREEN_POWER_DIM_LEAD_MS;
        if (dim_lead > in->timeout_ms) {
            dim_lead = in->timeout_ms;
        }
        if (in->pre_dim_enabled && delta >= (in->timeout_ms - dim_lead)) {
            uint8_t dim_b = (full_b < SCREEN_POWER_DIM_BRIGHTNESS_PCT)
                                ? full_b
                                : SCREEN_POWER_DIM_BRIGHTNESS_PCT;
            out->action = SCREEN_POWER_ACT_DIM;
            out->target_brightness = dim_b;
        } else {
            out->action = SCREEN_POWER_ACT_ON;
            out->target_brightness = full_b;
        }
        return;
    }

    /* Tela desligada por inatividade */
    out->target_brightness = 0U;
    if (in->sleep_mode == SCREEN_SLEEP_NONE || in->radios_busy) {
        out->action = SCREEN_POWER_ACT_OFF;
        return;
    }
    if (in->sleep_mode == SCREEN_SLEEP_LIGHT) {
        out->action = SCREEN_POWER_ACT_LIGHT_SLEEP;
        return;
    }
    /* SCREEN_SLEEP_DEEP */
    if (in->has_active_app) {
        out->action = SCREEN_POWER_ACT_LIGHT_SLEEP;
        return;
    }
    if ((delta - in->timeout_ms) < SCREEN_POWER_DEEP_SLEEP_DELAY_MS) {
        out->action = SCREEN_POWER_ACT_OFF;
        return;
    }
    out->action = SCREEN_POWER_ACT_DEEP_SLEEP;
}
