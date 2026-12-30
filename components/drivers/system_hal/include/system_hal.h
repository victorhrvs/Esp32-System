#ifndef SYSTEM_HAL_H
#define SYSTEM_HAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char chip_name[24];
    uint32_t cpu_freq_mhz;
    float chip_temp_c;
    bool has_temp;
    uint32_t ram_free_bytes;
    uint32_t ram_total_bytes;
    uint32_t psram_free_bytes;
    uint32_t psram_total_bytes;
    uint32_t flash_free_bytes;
    uint32_t flash_total_bytes;
    bool sd_mounted;
    uint64_t sd_free_bytes;
    uint64_t sd_total_bytes;
    float battery_voltage_v;
    bool has_battery;
    bool battery_charging;
    char reset_reason_str[16];
} system_hal_info_t;

#define SYSTEM_HAL_CHARGING_VBAT_THRESHOLD_V (4.22f)

typedef bool (*system_hal_provider_fn_t)(system_hal_info_t *out);

bool system_hal_eval_battery_charging(float vbat_v, bool has_battery, bool usb_connected);
const char *system_hal_reset_reason_to_str(int reason);
void system_hal_init(void);
void system_hal_set_provider(system_hal_provider_fn_t provider);
bool system_hal_get_info(system_hal_info_t *out);
void system_hal_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_HAL_H */
