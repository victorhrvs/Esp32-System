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

/**
 * @brief Retorna o último snapshot de até 2 pontos lidos (sem consumir nem fazer nova leitura I2C).
 *
 * Aplica as mesmas transformações de config (swap_xy / mirror_x / mirror_y) usadas por esp_lcd_touch_get_data().
 *
 * @return Número de pontos ativos (0..2).
 */
uint8_t esp_lcd_touch_axs5106_get_last_points(esp_lcd_touch_handle_t tp,
                                              uint16_t out_x[2],
                                              uint16_t out_y[2]);

/**
 * @brief Faz poll I2C direto quando há toque ativo e o snapshot está mais antigo que max_age_us.
 *
 * Sem toque ativo (s_last_points == 0), não realiza leitura I2C e apenas retorna o snapshot.
 * Deve ser chamada na mesma thread que executa esp_lcd_touch_read_data().
 *
 * @return Número de pontos ativos (0..2).
 */
uint8_t esp_lcd_touch_axs5106_poll_points(esp_lcd_touch_handle_t tp,
                                          uint16_t out_x[2],
                                          uint16_t out_y[2],
                                          uint32_t max_age_us);

#define ESP_LCD_TOUCH_IO_I2C_AXS5106_ADDRESS (0x63)

#ifdef __cplusplus
}
#endif
