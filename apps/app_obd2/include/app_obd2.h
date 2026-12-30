#ifndef APP_OBD2_H
#define APP_OBD2_H

#include <stdbool.h>
#include <stdint.h>
#include "app_manager.h"
#include "obd_reader.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_obd2_get_desc(void);

/* Helpers de inspecao para testes unitarios e smoke test */
bool app_obd2_is_running(void);
bool app_obd2_is_sim_mode(void);
void app_obd2_set_sim_mode(bool enabled);
obd_priority_t app_obd2_get_priority(void);
car_state_t app_obd2_get_car_state(void);
void app_obd2_get_stack_hwm(int *out_reader_bytes, int *out_logger_bytes);

#ifdef __cplusplus
}
#endif

#endif /* APP_OBD2_H */
