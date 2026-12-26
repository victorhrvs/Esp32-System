#ifndef PC_SIM_ESP_LVGL_PORT_H
#define PC_SIM_ESP_LVGL_PORT_H

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

bool lvgl_port_lock(uint32_t timeout_ms);
void lvgl_port_unlock(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_SIM_ESP_LVGL_PORT_H */
