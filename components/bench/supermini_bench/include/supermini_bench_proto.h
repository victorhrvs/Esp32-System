#ifndef SUPERMINI_BENCH_PROTO_H
#define SUPERMINI_BENCH_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BENCH_BRIDGE_PREFIX "@BRIDGE "

typedef enum {
    BENCH_CMD_NONE = 0,
    BENCH_CMD_UNKNOWN,
    BENCH_CMD_HELP,
    BENCH_CMD_STATUS,
    BENCH_CMD_WAKE,
    BENCH_CMD_SIM_ON,
    BENCH_CMD_SIM_OFF,
    BENCH_CMD_OBD_CSV,
    BENCH_CMD_MODE_OTA,
    BENCH_CMD_MODE_BLE,
} bench_cmd_type_t;

typedef enum {
    BENCH_EV_NONE = 0,
    BENCH_EV_CONN,
    BENCH_EV_TIME,
    BENCH_EV_GPS,
    BENCH_EV_STATE,
} bench_bridge_event_type_t;

typedef struct {
    bench_bridge_event_type_t type;
    bool connected;
    uint32_t epoch_sec;
    char payload[96];
} bench_bridge_event_t;

bench_cmd_type_t bench_proto_parse_cmd(const char *line, char *arg_out, size_t arg_sz);
bool bench_proto_parse_event(const char *line, bench_bridge_event_t *out);

size_t bench_proto_format_conn(bool connected, char *out, size_t sz);
size_t bench_proto_format_time(uint32_t epoch_sec, char *out, size_t sz);
size_t bench_proto_format_gps(const char *payload, char *out, size_t sz);
size_t bench_proto_format_state(const char *mode, bool connected, bool sim_enabled,
                                char *out, size_t sz);
size_t bench_proto_format_sim_obd_csv(uint32_t step, float speed_kmh,
                                      char *out, size_t sz);

#ifdef __cplusplus
}
#endif

#endif /* SUPERMINI_BENCH_PROTO_H */
