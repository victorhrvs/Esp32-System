#pragma once

#include "esp_lcd_touch.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Cria uma instância do driver de touch capacitivo AXS5106L via I2C.
 */
esp_err_t esp_lcd_touch_new_i2c_axs5106(i2c_master_dev_handle_t dev_handle,
                                        const esp_lcd_touch_config_t *config,
                                        esp_lcd_touch_handle_t *out_touch);

#define ESP_LCD_TOUCH_IO_I2C_AXS5106_ADDRESS (0x63)

#ifdef __cplusplus
}
#endif
