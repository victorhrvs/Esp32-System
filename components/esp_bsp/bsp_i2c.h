#ifndef BSP_I2C_H
#define BSP_I2C_H

#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

i2c_master_bus_handle_t bsp_i2c_init(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_I2C_H */
