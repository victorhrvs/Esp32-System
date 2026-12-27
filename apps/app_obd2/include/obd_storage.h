#ifndef OBD_STORAGE_H
#define OBD_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

float obd_storage_clamp_voltage_offset(float offset_v);
float obd_storage_load_voltage_offset(void);
bool obd_storage_save_voltage_offset(float offset_v);

void obd_storage_load_mac(uint8_t out_mac[6]);
bool obd_storage_save_mac(const uint8_t mac[6]);
bool obd_storage_reset_mac_default(void);

void obd_storage_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* OBD_STORAGE_H */
