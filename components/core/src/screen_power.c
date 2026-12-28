#include "screen_power.h"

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
