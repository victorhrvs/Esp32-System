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
    uint32_t elapsed = (uint32_t)(now_ms - last_activity_ms);
    if (elapsed >= timeout_ms) {
        return false;
    }
    return true;
}
