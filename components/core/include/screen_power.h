#ifndef SCREEN_POWER_H
#define SCREEN_POWER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCREEN_POWER_DEFAULT_TIMEOUT_MS (30000U)

/**
 * @brief Lógica pura que decide se o backlight deve permanecer ligado ou desligar.
 */
bool screen_power_evaluate(uint32_t now_ms,
                           uint32_t last_activity_ms,
                           uint32_t timeout_ms,
                           bool keep_screen_on,
                           bool is_currently_on);

#ifdef __cplusplus
}
#endif

#endif /* SCREEN_POWER_H */
