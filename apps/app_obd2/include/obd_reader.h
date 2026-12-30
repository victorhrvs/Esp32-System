#ifndef OBD_READER_H
#define OBD_READER_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "efficiency_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OBD_CONSUMPTION_SAMPLES 20 /* 20 x 500 ms = 10 s */

typedef enum {
    OBD_PRIORITY_NONE = 0,
    OBD_PRIORITY_CONSUMPTION,
    OBD_PRIORITY_VOLTAGE,
    OBD_PRIORITY_COOLANT,
    OBD_PRIORITY_IAT,
} obd_priority_t;

typedef enum {
    CAR_STATE_OFF = 0,
    CAR_STATE_ON = 1,
} car_state_t;

typedef struct {
    float fuel_cons;
    float voltage;
    float coolant_temp;
    float iat;
    float map;
    float rpm;
    float speed_obd;
    float throttle;
    bool throttle_valid;
    bool is_obd_device;
} obd_data_t;

typedef struct {
    uint8_t pid;
    float value;
    bool valid;
    bool is_voltage;
} obd_decoded_pid_t;

/* Lifecycle isolado do app_obd2 */
bool obd_reader_start(const uint8_t target_mac[6], uint32_t passkey, float voltage_offset_v);
void obd_reader_stop(void);
bool obd_reader_is_running(void);

/* Configuracao em runtime */
void obd_reader_set_voltage_offset(float offset_v);
float obd_reader_get_voltage_offset(void);
void obd_reader_set_priority(obd_priority_t priority);
obd_priority_t obd_reader_get_priority(void);
void obd_reader_set_sim_mode(bool enabled);
bool obd_reader_is_sim_mode(void);
void obd_reader_reset_trip(void);

/* Estado e telemetria */
car_state_t obd_reader_get_car_state(void);
void obd_reader_set_car_state(car_state_t state);
bool obd_reader_is_connected(void);
void obd_reader_get_data(obd_data_t *out_data);
void obd_reader_get_efficiency_snapshot(eff_snapshot_t *out_snap);
bool obd_reader_get_display_speed(float *out_kmh);
int obd_reader_format_phone_csv(char *out_buf, size_t max_len);

/* Tick periodico (executa simulacao ou polling no PC/host; leve no ESP32) */
void obd_reader_tick(uint32_t dt_ms);

/* Funcoes puras testaveis */
bool obd_reader_is_elm_error(const char *clean);
bool obd_reader_decode_clean_response(const char *clean, float voltage_offset_v, obd_decoded_pid_t *out);
bool obd_reader_parse_pid_00_mask(const char *response, uint32_t *out_mask);
void obd_reader_apply_pid_00_mask(uint32_t mask);
bool obd_reader_is_pid_supported(uint8_t pid);
uint8_t obd_reader_select_next_low_priority_pid(void);
uint8_t obd_reader_select_consumption_priority_pid(uint32_t step);
float obd_reader_calc_civic_fuel_flow(float map_kpa, float rpm, float iat_c);
float obd_reader_calc_inst_consumption(float speed_kmh, float rpm, float fuel_flow_l_s);
int obd_reader_get_stack_hwm_bytes(void);

/* Helpers para testes unitarios */
void obd_reader_inject_response_for_test(const char *raw_response);
void obd_reader_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* OBD_READER_H */
