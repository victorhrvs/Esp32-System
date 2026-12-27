#include "supermini_bench_proto.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool eq_nocase(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static bool starts_nocase(const char *s, const char *prefix)
{
    while (*prefix != '\0') {
        if (*s == '\0' || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return true;
}

static void trim_inplace(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    size_t start = 0;
    while (s[start] != '\0' && isspace((unsigned char)s[start])) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);
    }
}

bench_cmd_type_t bench_proto_parse_cmd(const char *line, char *arg_out, size_t arg_sz)
{
    if (arg_out != NULL && arg_sz > 0) {
        arg_out[0] = '\0';
    }
    if (line == NULL) {
        return BENCH_CMD_NONE;
    }

    char buf[160];
    snprintf(buf, sizeof(buf), "%s", line);
    trim_inplace(buf);
    if (buf[0] == '\0') {
        return BENCH_CMD_NONE;
    }

    if (eq_nocase(buf, "help") || strcmp(buf, "?") == 0) {
        return BENCH_CMD_HELP;
    }
    if (eq_nocase(buf, "status")) {
        return BENCH_CMD_STATUS;
    }
    if (eq_nocase(buf, "wake")) {
        return BENCH_CMD_WAKE;
    }
    if (eq_nocase(buf, "ota")) {
        return BENCH_CMD_MODE_OTA;
    }
    if (eq_nocase(buf, "ble")) {
        return BENCH_CMD_MODE_BLE;
    }
    if (starts_nocase(buf, "sim")) {
        char *rest = buf + 3;
        if (*rest == '\0' || !isspace((unsigned char)*rest)) {
            return BENCH_CMD_UNKNOWN;
        }
        trim_inplace(rest);
        if (eq_nocase(rest, "on")) {
            return BENCH_CMD_SIM_ON;
        }
        if (eq_nocase(rest, "off")) {
            return BENCH_CMD_SIM_OFF;
        }
        return BENCH_CMD_UNKNOWN;
    }
    if (starts_nocase(buf, "obd")) {
        char *rest = buf + 3;
        if (*rest == '\0' || !isspace((unsigned char)*rest)) {
            return BENCH_CMD_UNKNOWN;
        }
        trim_inplace(rest);
        if (rest[0] == '\0') {
            return BENCH_CMD_UNKNOWN;
        }
        if (arg_out != NULL && arg_sz > 0) {
            snprintf(arg_out, arg_sz, "%s", rest);
        }
        return BENCH_CMD_OBD_CSV;
    }

    return BENCH_CMD_UNKNOWN;
}

bool bench_proto_parse_event(const char *line, bench_bridge_event_t *out)
{
    if (line == NULL || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    char buf[160];
    snprintf(buf, sizeof(buf), "%s", line);
    trim_inplace(buf);

    const size_t pfx_len = strlen(BENCH_BRIDGE_PREFIX);
    if (strncmp(buf, BENCH_BRIDGE_PREFIX, pfx_len) != 0) {
        return false;
    }

    const char *body = buf + pfx_len;
    if (strncmp(body, "CONN ", 5) == 0) {
        const char *val = body + 5;
        if (strcmp(val, "1") == 0) {
            out->type = BENCH_EV_CONN;
            out->connected = true;
            return true;
        }
        if (strcmp(val, "0") == 0) {
            out->type = BENCH_EV_CONN;
            out->connected = false;
            return true;
        }
        return false;
    }

    if (strncmp(body, "TIME ", 5) == 0) {
        char *endp = NULL;
        unsigned long ep = strtoul(body + 5, &endp, 10);
        if (endp == (body + 5) || *endp != '\0' || ep == 0UL) {
            return false;
        }
        out->type = BENCH_EV_TIME;
        out->epoch_sec = (uint32_t)ep;
        return true;
    }

    if (strncmp(body, "GPS ", 4) == 0) {
        const char *raw = body + 4;
        if (raw[0] == '\0') {
            return false;
        }
        out->type = BENCH_EV_GPS;
        snprintf(out->payload, sizeof(out->payload), "%.*s",
                 (int)(sizeof(out->payload) - 1U), raw);
        return true;
    }

    if (strncmp(body, "STATE ", 6) == 0) {
        const char *raw = body + 6;
        if (raw[0] == '\0') {
            return false;
        }
        out->type = BENCH_EV_STATE;
        snprintf(out->payload, sizeof(out->payload), "%.*s",
                 (int)(sizeof(out->payload) - 1U), raw);
        return true;
    }

    return false;
}

static size_t safe_fmt_ret(int n, char *out, size_t sz)
{
    if (n < 0) {
        out[0] = '\0';
        return 0;
    }
    return ((size_t)n >= sz) ? (sz - 1U) : (size_t)n;
}

size_t bench_proto_format_conn(bool connected, char *out, size_t sz)
{
    if (out == NULL || sz == 0) {
        return 0;
    }
    return safe_fmt_ret(snprintf(out, sz, BENCH_BRIDGE_PREFIX "CONN %d\n", connected ? 1 : 0),
                        out, sz);
}

size_t bench_proto_format_time(uint32_t epoch_sec, char *out, size_t sz)
{
    if (out == NULL || sz == 0) {
        return 0;
    }
    return safe_fmt_ret(snprintf(out, sz, BENCH_BRIDGE_PREFIX "TIME %lu\n",
                                 (unsigned long)epoch_sec),
                        out, sz);
}

size_t bench_proto_format_gps(const char *payload, char *out, size_t sz)
{
    if (out == NULL || sz == 0 || payload == NULL || payload[0] == '\0') {
        if (out != NULL && sz > 0) {
            out[0] = '\0';
        }
        return 0;
    }
    return safe_fmt_ret(snprintf(out, sz, BENCH_BRIDGE_PREFIX "GPS %s\n", payload), out, sz);
}

size_t bench_proto_format_state(const char *mode, bool connected, bool sim_enabled,
                                char *out, size_t sz)
{
    if (out == NULL || sz == 0) {
        return 0;
    }
    return safe_fmt_ret(snprintf(out, sz, BENCH_BRIDGE_PREFIX "STATE mode=%s conn=%d sim=%d\n",
                                 mode != NULL ? mode : "unknown",
                                 connected ? 1 : 0,
                                 sim_enabled ? 1 : 0),
                        out, sz);
}

size_t bench_proto_format_sim_obd_csv(uint32_t step, float speed_kmh,
                                      char *out, size_t sz)
{
    if (out == NULL || sz == 0) {
        return 0;
    }
    double ph = (double)step * 0.25;
    double s_wave = sin(ph);
    double c_wave = cos(ph * 0.5);

    double speed = (speed_kmh >= 0.0f) ? (double)speed_kmh : (45.0 + 45.0 * s_wave);
    double fuel_cons = 13.5 + 5.0 * c_wave;
    double voltage = 14.0 + 0.2 * s_wave;
    double coolant = 89.0 + 3.0 * c_wave;
    double iat = 35.0 + 3.0 * s_wave;
    double map_kpa = 45.0 + 17.0 * fabs(s_wave);

    return safe_fmt_ret(snprintf(out, sz, "%.2f,%.1f,%.1f,%.1f,%.1f,%.1f",
                                 fuel_cons, voltage, coolant, iat, map_kpa, speed),
                        out, sz);
}
