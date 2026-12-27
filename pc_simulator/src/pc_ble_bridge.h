#ifndef PC_BLE_BRIDGE_H
#define PC_BLE_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool pc_ble_bridge_open(const char *com_port);
void pc_ble_bridge_close(void);
bool pc_ble_bridge_is_open(void);

void pc_ble_bridge_poll(uint32_t now_ms);
bool pc_ble_bridge_feed_line(const char *line, uint32_t now_ms);

bool pc_ble_bridge_send_cmd(const char *cmd);
bool pc_ble_bridge_send_obd_csv(const char *csv);
bool pc_ble_bridge_send_wake(void);

/* Atalhos locais no simulador de PC (sem precisar de placa fisica) */
void pc_ble_bridge_toggle_local_phone(uint32_t now_ms);
void pc_ble_bridge_toggle_local_gps(uint32_t now_ms);
void pc_ble_bridge_trigger_wake(void);
void pc_ble_bridge_tick_local_gps(uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* PC_BLE_BRIDGE_H */
