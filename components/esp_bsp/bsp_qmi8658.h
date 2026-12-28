#ifndef BSP_QMI8658_H
#define BSP_QMI8658_H

#include <stdbool.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BSP_QMI8658_I2C_ADDR    (0x6B)
#define BSP_QMI8658_SWAP_XY     (0)
#define BSP_QMI8658_INVERT_X    (0)
#define BSP_QMI8658_INVERT_Y    (0)

/**
 * @brief Sonda e inicializa o IMU QMI8658 no barramento I2C compartilhado.
 *
 * Inicia o sensor em power-down (CTRL7=0x00) ate bsp_qmi8658_set_enabled(true).
 * Seguro em placas sem IMU (nao usa ESP_ERROR_CHECK; retorna false).
 */
bool bsp_qmi8658_init(i2c_master_bus_handle_t bus_handle);

/**
 * @brief Retorna true se o QMI8658 foi detectado e inicializado com sucesso.
 */
bool bsp_qmi8658_is_present(void);

/**
 * @brief Liga ou desliga apenas o acelerometro (CTRL7=0x01 / 0x00).
 *
 * So executa escrita I2C quando o estado desejado muda.
 */
void bsp_qmi8658_set_enabled(bool enabled);

/**
 * @brief Le aceleracao (em g) se houver nova amostra disponivel em STATUS0.
 */
bool bsp_qmi8658_read_accel_g(float *ax_g, float *ay_g, float *az_g);

#ifdef __cplusplus
}
#endif

#endif /* BSP_QMI8658_H */
