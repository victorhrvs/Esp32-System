#ifndef SCREEN_POWER_H
#define SCREEN_POWER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCREEN_POWER_DEFAULT_TIMEOUT_MS   (30000U)
#define SCREEN_POWER_DIM_LEAD_MS          (10000U)
#define SCREEN_POWER_DIM_SHORT_LEAD_MS    (5000U)
#define SCREEN_POWER_DIM_BRIGHTNESS_PCT   (15U)
#define SCREEN_POWER_DEEP_SLEEP_DELAY_MS  (10000U)

typedef enum {
    SCREEN_SLEEP_NONE  = 0,
    SCREEN_SLEEP_LIGHT = 1,
    SCREEN_SLEEP_DEEP  = 2
} screen_sleep_mode_t;

typedef enum {
    SCREEN_POWER_ACT_ON          = 0,
    SCREEN_POWER_ACT_DIM         = 1,
    SCREEN_POWER_ACT_OFF         = 2,
    SCREEN_POWER_ACT_LIGHT_SLEEP = 3,
    SCREEN_POWER_ACT_DEEP_SLEEP  = 4
} screen_power_action_t;

typedef struct {
    uint32_t now_ms;
    uint32_t last_activity_ms;
    uint32_t timeout_ms;
    bool pre_dim_enabled;
    screen_sleep_mode_t sleep_mode;
    uint8_t configured_brightness;
    bool keep_screen_on;
    bool has_active_app;
    bool radios_busy;
    bool is_currently_on;
} screen_power_input_t;

typedef struct {
    screen_power_action_t action;
    uint8_t target_brightness;
} screen_power_output_t;

/**
 * @brief Lógica pura que decide se o backlight deve permanecer ligado ou desligar.
 */
bool screen_power_evaluate(uint32_t now_ms,
                           uint32_t last_activity_ms,
                           uint32_t timeout_ms,
                           bool keep_screen_on,
                           bool is_currently_on);

/**
 * @brief Avalia estado completo de energia da tela (brilho, pré-escurecer, light/deep sleep).
 */
void screen_power_step(const screen_power_input_t *in, screen_power_output_t *out);

#ifdef __cplusplus
}
#endif

#endif /* SCREEN_POWER_H */
