#ifndef POWER_GUARD_H
#define POWER_GUARD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POWER_GUARD_MIN_PRESENT_VBAT_V  (2.00f)
#define POWER_GUARD_BAT_WARN_ENTER_V    (3.45f)
#define POWER_GUARD_BAT_WARN_EXIT_V     (3.55f)
#define POWER_GUARD_BAT_CRIT_V          (3.30f)
#define POWER_GUARD_BAT_BRIGHTNESS_CAP  (40U)

#define POWER_GUARD_TEMP_WARN_ENTER_C   (65.0f)
#define POWER_GUARD_TEMP_WARN_EXIT_C    (60.0f)
#define POWER_GUARD_TEMP_CRIT_C         (75.0f)
#define POWER_GUARD_TEMP_BRIGHTNESS_CAP (50U)

#define POWER_GUARD_CRIT_DEBOUNCE_MS    (10000U)

typedef enum {
    POWER_GUARD_SHUTDOWN_NONE = 0,
    POWER_GUARD_SHUTDOWN_LOW_BATTERY,
    POWER_GUARD_SHUTDOWN_OVER_TEMP,
} power_guard_shutdown_reason_t;

typedef struct {
    bool low_bat_warn;
    bool thermal_warn;
    bool bat_crit_armed;
    uint32_t bat_crit_since_ms;
    bool temp_crit_armed;
    uint32_t temp_crit_since_ms;
} power_guard_state_t;

typedef struct {
    uint32_t now_ms;
    bool has_battery;
    float battery_voltage_v;
    bool battery_charging;
    bool has_temp;
    float chip_temp_c;
    bool ota_busy;
} power_guard_input_t;

typedef struct {
    bool low_bat_warn;
    bool thermal_warn;
    uint8_t max_brightness_pct;
    bool request_deep_sleep;
    power_guard_shutdown_reason_t shutdown_reason;
} power_guard_output_t;

void power_guard_init(power_guard_state_t *st);
void power_guard_step(power_guard_state_t *st,
                      const power_guard_input_t *in,
                      power_guard_output_t *out);

#ifdef __cplusplus
}
#endif

#endif /* POWER_GUARD_H */
