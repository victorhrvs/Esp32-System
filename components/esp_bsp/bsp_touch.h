#ifndef BSP_TOUCH_H
#define BSP_TOUCH_H

#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle,
                    i2c_master_bus_handle_t bus_handle,
                    uint16_t xmax,
                    uint16_t ymax,
                    uint16_t rotation);

#ifdef __cplusplus
}
#endif

#endif /* BSP_TOUCH_H */
