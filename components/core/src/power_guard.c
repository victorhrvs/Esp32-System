#include "power_guard.h"

#include <string.h>

void power_guard_init(power_guard_state_t *st)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
}

void power_guard_step(power_guard_state_t *st,
                      const power_guard_input_t *in,
                      power_guard_output_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->max_brightness_pct = 100U;
    out->shutdown_reason = POWER_GUARD_SHUTDOWN_NONE;

    if (st == NULL || in == NULL) {
        return;
    }

    /* 1. Protecao de bateria LiPo 1S (ignorada em USB-only / pino flutuante < 2.0 V) */
    bool bat_valid = in->has_battery && (in->battery_voltage_v >= POWER_GUARD_MIN_PRESENT_VBAT_V);
    if (!bat_valid || in->battery_charging) {
        st->low_bat_warn = false;
        st->bat_crit_armed = false;
    } else {
        if (!st->low_bat_warn && in->battery_voltage_v <= POWER_GUARD_BAT_WARN_ENTER_V) {
            st->low_bat_warn = true;
        } else if (st->low_bat_warn && in->battery_voltage_v >= POWER_GUARD_BAT_WARN_EXIT_V) {
            st->low_bat_warn = false;
        }

        if (!in->ota_busy && in->battery_voltage_v <= POWER_GUARD_BAT_CRIT_V) {
            if (!st->bat_crit_armed) {
                st->bat_crit_armed = true;
                st->bat_crit_since_ms = in->now_ms;
            } else if ((int32_t)(in->now_ms - st->bat_crit_since_ms) >=
                       (int32_t)POWER_GUARD_CRIT_DEBOUNCE_MS) {
                out->request_deep_sleep = true;
                out->shutdown_reason = POWER_GUARD_SHUTDOWN_LOW_BATTERY;
            }
        } else {
            st->bat_crit_armed = false;
        }
    }

    /* 2. Protecao termica (ativa mesmo em carga — LiPo 802040 2 fios nao tem NTC) */
    if (!in->has_temp) {
        st->thermal_warn = false;
        st->temp_crit_armed = false;
    } else {
        if (!st->thermal_warn && in->chip_temp_c >= POWER_GUARD_TEMP_WARN_ENTER_C) {
            st->thermal_warn = true;
        } else if (st->thermal_warn && in->chip_temp_c <= POWER_GUARD_TEMP_WARN_EXIT_C) {
            st->thermal_warn = false;
        }

        if (!in->ota_busy && in->chip_temp_c >= POWER_GUARD_TEMP_CRIT_C) {
            if (!st->temp_crit_armed) {
                st->temp_crit_armed = true;
                st->temp_crit_since_ms = in->now_ms;
            } else if ((int32_t)(in->now_ms - st->temp_crit_since_ms) >=
                       (int32_t)POWER_GUARD_CRIT_DEBOUNCE_MS) {
                out->request_deep_sleep = true;
                if (out->shutdown_reason == POWER_GUARD_SHUTDOWN_NONE) {
                    out->shutdown_reason = POWER_GUARD_SHUTDOWN_OVER_TEMP;
                }
            }
        } else {
            st->temp_crit_armed = false;
        }
    }

    /* 3. Limite efetivo de brilho (sem sobrescrever preferencia NVS do usuario) */
    uint8_t cap = 100U;
    if (st->low_bat_warn && cap > POWER_GUARD_BAT_BRIGHTNESS_CAP) {
        cap = POWER_GUARD_BAT_BRIGHTNESS_CAP;
    }
    if (st->thermal_warn && cap > POWER_GUARD_TEMP_BRIGHTNESS_CAP) {
        cap = POWER_GUARD_TEMP_BRIGHTNESS_CAP;
    }

    out->low_bat_warn = st->low_bat_warn;
    out->thermal_warn = st->thermal_warn;
    out->max_brightness_pct = cap;
}
