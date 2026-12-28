#include "auto_rotate.h"

#include <stddef.h>

static float abs_f32(float v)
{
    return (v < 0.0f) ? -v : v;
}

static uint16_t normalize_deg(uint16_t deg)
{
    if (deg == 0U || deg == 90U || deg == 180U || deg == 270U) {
        return deg;
    }
    return 90U;
}

static bool classify_orientation(float ax_g, float ay_g, float az_g, uint16_t *out_deg)
{
    float mag_sq = ax_g * ax_g + ay_g * ay_g + az_g * az_g;
    if (mag_sq < AUTO_ROTATE_MIN_MAG_SQ || mag_sq > AUTO_ROTATE_MAX_MAG_SQ) {
        return false;
    }
    if (abs_f32(az_g) > AUTO_ROTATE_FLAT_Z_G) {
        return false;
    }

    float abs_x = abs_f32(ax_g);
    float abs_y = abs_f32(ay_g);

    if (abs_x >= AUTO_ROTATE_MIN_AXIS_G && abs_x >= abs_y * AUTO_ROTATE_HYST_RATIO) {
        *out_deg = (ax_g >= 0.0f) ? 90U : 270U;
        return true;
    }
    if (abs_y >= AUTO_ROTATE_MIN_AXIS_G && abs_y >= abs_x * AUTO_ROTATE_HYST_RATIO) {
        *out_deg = (ay_g >= 0.0f) ? 0U : 180U;
        return true;
    }
    return false;
}

void auto_rotate_init(auto_rotate_state_t *st, uint16_t initial_deg, uint32_t debounce_ms)
{
    if (st == NULL) {
        return;
    }
    st->current_deg = normalize_deg(initial_deg);
    st->candidate_deg = st->current_deg;
    st->has_candidate = false;
    st->candidate_since_ms = 0U;
    st->debounce_ms = (debounce_ms > 0U) ? debounce_ms : AUTO_ROTATE_DEFAULT_DEBOUNCE_MS;
}

void auto_rotate_reset(auto_rotate_state_t *st, uint16_t current_deg)
{
    if (st == NULL) {
        return;
    }
    st->current_deg = normalize_deg(current_deg);
    st->candidate_deg = st->current_deg;
    st->has_candidate = false;
    st->candidate_since_ms = 0U;
}

bool auto_rotate_step(auto_rotate_state_t *st,
                      float ax_g,
                      float ay_g,
                      float az_g,
                      uint32_t now_ms,
                      uint16_t *out_deg)
{
    if (st == NULL || out_deg == NULL) {
        return false;
    }

    uint16_t detected = st->current_deg;
    if (!classify_orientation(ax_g, ay_g, az_g, &detected) || detected == st->current_deg) {
        st->has_candidate = false;
        return false;
    }

    if (!st->has_candidate || st->candidate_deg != detected) {
        st->has_candidate = true;
        st->candidate_deg = detected;
        st->candidate_since_ms = now_ms;
        return false;
    }

    if ((uint32_t)(now_ms - st->candidate_since_ms) >= st->debounce_ms) {
        st->current_deg = detected;
        st->has_candidate = false;
        *out_deg = detected;
        return true;
    }
    return false;
}
