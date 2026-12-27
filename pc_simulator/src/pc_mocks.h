#ifndef PC_MOCKS_H
#define PC_MOCKS_H

#include <stdint.h>
#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void pc_mocks_init(lv_display_t *disp);
uint16_t pc_mocks_get_rotation(void);
void pc_mocks_set_rotation(uint16_t deg);
uint16_t pc_mocks_toggle_rotation(void);
uint8_t pc_mocks_get_brightness(void);
void pc_mocks_set_brightness(uint8_t brightness);
void pc_mocks_trigger_example(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_MOCKS_H */
