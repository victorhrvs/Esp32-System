#ifndef SYSTEM_CONFIG_STORAGE_H
#define SYSTEM_CONFIG_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool system_config_is_valid_rotation(uint16_t rotation);
uint8_t system_config_clamp_brightness(int brightness);

uint16_t system_config_load_rotation(uint16_t default_rotation);
bool system_config_save_rotation(uint16_t rotation);

uint8_t system_config_load_brightness(uint8_t default_brightness);
bool system_config_save_brightness(uint8_t brightness);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_CONFIG_STORAGE_H */
