#include "pc_ble_bridge.h"
#include "supermini_bench_proto.h"
#include "phone_sync.h"
#include "system_info_screen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

static HANDLE s_serial = INVALID_HANDLE_VALUE;
static char s_rx_line[256];
static size_t s_rx_len = 0U;

static bool s_local_gps_active = false;
static uint32_t s_last_local_gps_ms = 0U;
static uint32_t s_local_gps_step = 0U;

bool pc_ble_bridge_is_open(void)
{
    return (s_serial != INVALID_HANDLE_VALUE);
}

bool pc_ble_bridge_send_cmd(const char *cmd)
{
    if (s_serial == INVALID_HANDLE_VALUE || cmd == NULL || cmd[0] == '\0') {
        return false;
    }
    char out[192];
    int n = snprintf(out, sizeof(out), "%s\n", cmd);
    if (n <= 0 || (size_t)n >= sizeof(out)) {
        return false;
    }
    DWORD written = 0;
    return (WriteFile(s_serial, out, (DWORD)n, &written, NULL) != 0 && written == (DWORD)n);
}

bool pc_ble_bridge_send_obd_csv(const char *csv)
{
    if (csv == NULL || csv[0] == '\0') {
        return false;
    }
    char cmd[128];
    int n = snprintf(cmd, sizeof(cmd), "obd %s", csv);
    if (n <= 0 || (size_t)n >= sizeof(cmd)) {
        return false;
    }
    return pc_ble_bridge_send_cmd(cmd);
}

bool pc_ble_bridge_send_wake(void)
{
    return pc_ble_bridge_send_cmd("wake");
}

bool pc_ble_bridge_open(const char *com_port)
{
    pc_ble_bridge_close();
    if (com_port == NULL || com_port[0] == '\0') {
        return false;
    }

    char path[64];
    if (strncmp(com_port, "\\\\.\\", 4) == 0) {
        snprintf(path, sizeof(path), "%s", com_port);
    } else {
        snprintf(path, sizeof(path), "\\\\.\\%s", com_port);
    }

    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "[bridge] Falha ao abrir %s (erro Win32=%lu)\n",
                com_port, (unsigned long)GetLastError());
        return false;
    }

    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (GetCommState(h, &dcb)) {
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        (void)SetCommState(h, &dcb);
    }

    COMMTIMEOUTS to;
    memset(&to, 0, sizeof(to));
    to.ReadIntervalTimeout = MAXDWORD;
    to.ReadTotalTimeoutMultiplier = 0;
    to.ReadTotalTimeoutConstant = 0;
    to.WriteTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant = 50;
    (void)SetCommTimeouts(h, &to);

    s_serial = h;
    s_rx_len = 0U;
    printf("[bridge] Conectado ao SuperMini em %s (115200 bps)\n", com_port);
    fflush(stdout);
    (void)pc_ble_bridge_send_cmd("status");
    return true;
}

void pc_ble_bridge_close(void)
{
    if (s_serial != INVALID_HANDLE_VALUE) {
        CloseHandle(s_serial);
        s_serial = INVALID_HANDLE_VALUE;
    }
    s_rx_len = 0U;
}

bool pc_ble_bridge_feed_line(const char *line, uint32_t now_ms)
{
    bench_bridge_event_t ev;
    if (!bench_proto_parse_event(line, &ev)) {
        return false;
    }

    switch (ev.type) {
        case BENCH_EV_CONN:
            phone_sync_on_connection_changed(ev.connected);
            system_info_screen_refresh_now();
            printf("[bridge] Android %s\n", ev.connected ? "CONECTADO" : "DESCONECTADO");
            fflush(stdout);
            return true;
        case BENCH_EV_TIME:
            phone_sync_on_time_sync(ev.epoch_sec);
            printf("[bridge] Relogio sincronizado: %lu\n", (unsigned long)ev.epoch_sec);
            fflush(stdout);
            return true;
        case BENCH_EV_GPS:
            phone_sync_on_gps_payload(ev.payload, now_ms);
            system_info_screen_refresh_now();
            printf("[bridge] GPS: %s\n", ev.payload);
            fflush(stdout);
            return true;
        case BENCH_EV_STATE:
            printf("[bridge] Estado placa: %s\n", ev.payload);
            fflush(stdout);
            return true;
        default:
            return false;
    }
}

void pc_ble_bridge_poll(uint32_t now_ms)
{
    if (s_serial == INVALID_HANDLE_VALUE) {
        return;
    }
    char chunk[256];
    DWORD read_n = 0;
    if (!ReadFile(s_serial, chunk, sizeof(chunk), &read_n, NULL) || read_n == 0) {
        return;
    }
    for (DWORD i = 0; i < read_n; i++) {
        char ch = chunk[i];
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            s_rx_line[s_rx_len] = '\0';
            if (s_rx_len > 0U && !pc_ble_bridge_feed_line(s_rx_line, now_ms)) {
                printf("[supermini] %s\n", s_rx_line);
                fflush(stdout);
            }
            s_rx_len = 0U;
        } else if (s_rx_len + 1U < sizeof(s_rx_line)) {
            s_rx_line[s_rx_len++] = ch;
        }
    }
}

void pc_ble_bridge_toggle_local_phone(uint32_t now_ms)
{
    (void)now_ms;
    if (pc_ble_bridge_is_open()) {
        printf("[bridge] Modo ponte ativo: conecte/desconecte pelo AutoMonitor no Android.\n");
        fflush(stdout);
        return;
    }
    bool next = !phone_sync_is_connected();
    phone_sync_on_connection_changed(next);
    if (!next) {
        s_local_gps_active = false;
    }
    system_info_screen_refresh_now();
    printf("[sim_android] Android simulado %s\n", next ? "CONECTADO" : "DESCONECTADO");
    fflush(stdout);
}

void pc_ble_bridge_toggle_local_gps(uint32_t now_ms)
{
    if (pc_ble_bridge_is_open()) {
        printf("[bridge] Modo ponte ativo: GPS vem do Android real.\n");
        fflush(stdout);
        return;
    }
    s_local_gps_active = !s_local_gps_active;
    if (s_local_gps_active) {
        if (!phone_sync_is_connected()) {
            phone_sync_on_connection_changed(true);
        }
        s_last_local_gps_ms = now_ms - 1000U;
        pc_ble_bridge_tick_local_gps(now_ms);
    }
    printf("[sim_android] GPS simulado: %s\n", s_local_gps_active ? "ON" : "OFF");
    fflush(stdout);
}

void pc_ble_bridge_trigger_wake(void)
{
    if (pc_ble_bridge_is_open()) {
        bool ok = pc_ble_bridge_send_wake();
        printf("[bridge] Wake CAR_ON enviado ao SuperMini: %s\n", ok ? "OK" : "FALHA");
    } else {
        bool ok = phone_sync_trigger_wake();
        printf("[sim_android] Wake CAR_ON local: %s\n", ok ? "OK" : "inativo");
    }
    fflush(stdout);
}

void pc_ble_bridge_tick_local_gps(uint32_t now_ms)
{
    if (pc_ble_bridge_is_open() || !s_local_gps_active) {
        return;
    }
    if ((uint32_t)(now_ms - s_last_local_gps_ms) < 1000U) {
        return;
    }
    s_last_local_gps_ms = now_ms;

    double ph = (double)(s_local_gps_step++) * 0.2;
    double spd = 55.0 + 35.0 * sin(ph);
    double lat = -23.5505 + 0.0010 * sin(ph * 0.5);
    double lon = -46.6333 + 0.0010 * cos(ph * 0.5);
    char payload[96];
    snprintf(payload, sizeof(payload), "%.5f,%.5f,%.1f,4.0", lat, lon, spd);
    phone_sync_on_gps_payload(payload, now_ms);
    system_info_screen_refresh_now();
}
