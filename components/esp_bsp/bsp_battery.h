#ifndef BSP_BATTERY_H
#define BSP_BATTERY_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void bsp_battery_init(void);
bool bsp_battery_get_voltage(float *voltage, uint16_t *adc_value);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BATTERY_H */
