#include "obd_reader.h"
#include "obd_logger.h"
#include "ble_service.h"
#include "phone_sync.h"
#include "system_config_storage.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"

static const char *TAG = "obd_reader";

#define OBD_RX_BUF_SIZE 128

typedef enum {
    OBD_INIT_IDLE = 0,
    OBD_INIT_ATZ,
    OBD_INIT_ATE0,
    OBD_INIT_ATSP3,
    OBD_INIT_PID00,
    OBD_INIT_SETTLE,
    OBD_INIT_READY,
} obd_init_state_t;

typedef enum {
    QUERY_COOLANT = 0,
    QUERY_THROTTLE,
    QUERY_VOLTAGE,
    QUERY_MAP,
    QUERY_RPM,
    QUERY_IAT,
    QUERY_SPEED,
    QUERY_LOW_PRIO,
} obd_query_state_t;

typedef struct {
    uint8_t pid;
    const char *hex_str;
    const char *desc;
    bool supported;
} obd_pid_info_t;

static obd_pid_info_t s_obd_pids[] = {
    {0x01, "01", "DTCs & Status de Monitores", true},
    {0x02, "02", "DTC de Freeze Frame", false},
    {0x03, "03", "Status Sist. Combustivel", true},
    {0x04, "04", "Engine Load (Carga Calculada)", true},
    {0x05, "05", "Temp. Fluido Arrefecimento", true},
    {0x06, "06", "Short Term Fuel Trim", true},
    {0x07, "07", "Long Term Fuel Trim", true},
    {0x0B, "0B", "Pressao Coletor (MAP)", true},
    {0x0C, "0C", "Engine RPM (Giro do Motor)", true},
    {0x0D, "0D", "Velocidade do Veiculo", true},
    {0x0E, "0E", "Timing Advance (Ignicao)", true},
    {0x0F, "0F", "Temp. do Ar de Admissao", true},
    {0x11, "11", "Throttle Pos (Borboleta)", true},
    {0x15, "15", "O2 Sensor Voltage (Banco 1)", true},
    {0x1C, "1C", "OBD Standard Conformance", true},
    {0x20, "20", "PIDs 21-40 Suportados", true}
};
#define OBD_PIDS_COUNT ((int)(sizeof(s_obd_pids) / sizeof(s_obd_pids[0])))

static void restore_default_civic_pids(void)
{
    static const bool k_defaults[16] = {
        true, false, true, true, true, true, true, true,
        true, true, true, true, true, true, true, true
    };
    for (int i = 0; i < OBD_PIDS_COUNT; i++) {
        s_obd_pids[i].supported = k_defaults[i];
    }
}

static bool s_running = false;
static bool s_connected = false;
static bool s_sim_mode = false;
static obd_priority_t s_priority = OBD_PRIORITY_NONE;
static car_state_t s_car_state = CAR_STATE_OFF;
static float s_voltage_offset_v = 0.0f;

static obd_data_t s_real = {0};
static obd_data_t s_sim = {0};
static float s_cons_buf[OBD_CONSUMPTION_SAMPLES] = {0};
static int s_cons_idx = 0;

static eff_tracker_t s_real_eff;
static eff_sim_t s_sim_eff;
static eff_snapshot_t s_sim_eff_snap;
static float s_sim_speed_kmh = 0.0f;
static bool s_eff_inited = false;

static float s_sim_temp_trend = 0.5f;
static float s_sim_volt_trend = 0.08f;
static float s_sim_iat_trend = 0.4f;
static float s_sim_raw_cons = 12.0f;
static uint32_t s_sim_acc_ms = 0U;

static char s_rx_buf[OBD_RX_BUF_SIZE] = {0};
static int s_rx_len = 0;
static obd_init_state_t s_init_state = OBD_INIT_IDLE;
static bool s_awaiting_rsp = false;
static uint32_t s_last_query_ms = 0U;
static uint32_t s_last_ecu_ms = 0U;
static uint32_t s_last_cons_ms = 0U;
static uint32_t s_last_sim_notify_ms = 0U;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static uint32_t s_settle_start_ms = 0U;
static uint32_t s_off_probe_ms = 0U;
static uint8_t s_off_probe_step = 0U;
static uint8_t s_off_comm_fail_streak = 0U;
static uint32_t s_last_err_log_ms = 0U;
static uint32_t s_query_timeout_streak = 0U;
static char s_last_err_str[32] = {0};
static char s_last_rsp_str[32] = {0};
static obd_query_state_t s_query_idx = QUERY_COOLANT;
static bool s_last_query_prio = false;
static bool s_prio_alt_tick = false;
static uint32_t s_cons_prio_step = 0U;
#endif
static int s_low_prio_idx = -1;

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_timer.h"
#if defined(CONFIG_ESP_TASK_WDT_EN)
#include "esp_task_wdt.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static SemaphoreHandle_t s_mux = NULL;
static QueueHandle_t s_rx_queue = NULL;
static TaskHandle_t s_task_handle = NULL;
static volatile bool s_stop_req = false;

static void lock_obd(void)
{
    if (s_mux == NULL) s_mux = xSemaphoreCreateMutex();
    if (s_mux != NULL) xSemaphoreTake(s_mux, portMAX_DELAY);
}
static void unlock_obd(void)
{
    if (s_mux != NULL) xSemaphoreGive(s_mux);
}
static uint32_t obd_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}
#else
static void lock_obd(void) {}
static void unlock_obd(void) {}
static uint32_t obd_now_ms(void) { return 0U; }
#endif

/* --- Funcoes puras testaveis --- */

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

static bool parse_hex_u8(const char *p, uint8_t *out)
{
    if (p == NULL || out == NULL || !isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1])) {
        return false;
    }
    int hi = hex_nibble(p[0]);
    int lo = hex_nibble(p[1]);
    if (hi < 0 || lo < 0) return false;
    *out = (uint8_t)((hi << 4) | lo);
    return true;
}

static const char *find_businit_obd_payload(const char *clean)
{
    if (clean == NULL || strstr(clean, "BUSINIT") == NULL) {
        return NULL;
    }
    if (strstr(clean, "ERROR") != NULL ||
        strstr(clean, "UNABLETOCONNECT") != NULL ||
        strstr(clean, "NODATA") != NULL ||
        strstr(clean, "CANERROR") != NULL ||
        strstr(clean, "STOPPED") != NULL) {
        return NULL;
    }
    const char *p = strstr(clean, "41");
    while (p != NULL) {
        if (isxdigit((unsigned char)p[2]) && isxdigit((unsigned char)p[3]) &&
            isxdigit((unsigned char)p[4]) && isxdigit((unsigned char)p[5])) {
            return p;
        }
        p = strstr(p + 2, "41");
    }
    return NULL;
}

bool obd_reader_is_elm_error(const char *clean)
{
    if (clean == NULL || clean[0] == '\0') {
        return true;
    }
    if (strstr(clean, "NODATA") != NULL ||
        strstr(clean, "UNABLETOCONNECT") != NULL ||
        strstr(clean, "CANERROR") != NULL ||
        strstr(clean, "STOPPED") != NULL ||
        strstr(clean, "ERROR") != NULL ||
        strcmp(clean, "?") == 0) {
        return true;
    }
    if (strstr(clean, "BUSINIT") != NULL) {
        return (find_businit_obd_payload(clean) == NULL);
    }
    return false;
}

bool obd_reader_decode_clean_response(const char *clean, float voltage_offset_v, obd_decoded_pid_t *out)
{
    if (out == NULL) return false;
    memset(out, 0, sizeof(*out));
    if (clean == NULL || clean[0] == '\0' || obd_reader_is_elm_error(clean)) {
        return false;
    }
    const char *bus_payload = find_businit_obd_payload(clean);
    if (bus_payload != NULL) {
        clean = bus_payload;
    }

    if (strncmp(clean, "41", 2) == 0) {
        uint8_t pid = 0, a = 0, b = 0;
        if (!parse_hex_u8(clean + 2, &pid) || !parse_hex_u8(clean + 4, &a)) {
            return false;
        }
        float val = 0.0f;
        switch (pid) {
            case 0x05: val = (float)((int)a - 40); break;
            case 0x11: val = (float)a * 100.0f / 255.0f; break;
            case 0x0B: val = (float)a; break;
            case 0x0C:
                if (!parse_hex_u8(clean + 6, &b)) return false;
                val = (float)((int)a * 256 + (int)b) / 4.0f;
                break;
            case 0x0F: val = (float)((int)a - 40); break;
            case 0x0D: val = (float)a; break;
            case 0x01: val = (float)(a & 0x7F); break;
            case 0x03: val = (float)a; break;
            case 0x04: val = (float)a * 100.0f / 255.0f; break;
            case 0x06:
            case 0x07: val = ((int)a - 128) * 100.0f / 128.0f; break;
            case 0x0E: val = ((int)a - 128) / 2.0f; break;
            case 0x15: val = (float)a * 0.005f; break;
            case 0x1C: val = (float)a; break;
            default: return false;
        }
        out->pid = pid;
        out->value = val;
        out->valid = true;
        out->is_voltage = false;
        return true;
    }

    char *endptr = NULL;
    float volt = strtof(clean, &endptr);
    if (endptr != clean && isfinite(volt)) {
        bool suffix_ok = (*endptr == '\0') ||
                         ((*endptr == 'V' || *endptr == 'v') && endptr[1] == '\0');
        if (suffix_ok && volt > 5.0f && volt < 20.0f) {
            float calibrated = volt + voltage_offset_v;
            if (calibrated < 0.0f) calibrated = 0.0f;
            out->pid = 0;
            out->value = calibrated;
            out->valid = true;
            out->is_voltage = true;
            return true;
        }
    }
    return false;
}

bool obd_reader_parse_pid_00_mask(const char *response, uint32_t *out_mask)
{
    if (response == NULL || out_mask == NULL) {
        return false;
    }
    char clean[OBD_RX_BUF_SIZE];
    int clen = 0;
    for (int i = 0; response[i] != '\0' && clen < OBD_RX_BUF_SIZE - 1; i++) {
        char c = response[i];
        if (c != ' ' && c != '\r' && c != '\n' && c != '>') {
            clean[clen++] = (char)toupper((unsigned char)c);
        }
    }
    clean[clen] = '\0';

    const char *ptr = strstr(clean, "4100");
    if (ptr == NULL) {
        return false;
    }
    ptr += 4;
    if (strlen(ptr) < 8) {
        return false;
    }
    for (int i = 0; i < 8; i++) {
        if (!isxdigit((unsigned char)ptr[i])) {
            return false;
        }
    }
    char hex[9];
    memcpy(hex, ptr, 8);
    hex[8] = '\0';
    *out_mask = (uint32_t)strtoul(hex, NULL, 16);
    return true;
}

void obd_reader_apply_pid_00_mask(uint32_t mask)
{
    lock_obd();
    for (int i = 0; i < OBD_PIDS_COUNT; i++) {
        uint8_t p = s_obd_pids[i].pid;
        if (p >= 0x01 && p <= 0x20) {
            s_obd_pids[i].supported = ((mask & (1UL << (32 - p))) != 0U);
        }
    }
    unlock_obd();
}

bool obd_reader_is_pid_supported(uint8_t pid)
{
    for (int i = 0; i < OBD_PIDS_COUNT; i++) {
        if (s_obd_pids[i].pid == pid) {
            return s_obd_pids[i].supported;
        }
    }
    return false;
}

uint8_t obd_reader_select_next_low_priority_pid(void)
{
    for (int i = 0; i < OBD_PIDS_COUNT; i++) {
        s_low_prio_idx = (s_low_prio_idx + 1) % OBD_PIDS_COUNT;
        obd_pid_info_t *info = &s_obd_pids[s_low_prio_idx];
        if (info->supported &&
            info->pid != 0x05 && info->pid != 0x11 &&
            info->pid != 0x0B && info->pid != 0x0C &&
            info->pid != 0x0F && info->pid != 0x0D &&
            info->pid != 0x20 && info->pid != 0x00) {
            return info->pid;
        }
    }
    return 0x05; /* fallback seguro */
}

uint8_t obd_reader_select_consumption_priority_pid(uint32_t step)
{
    uint32_t idx = step % 17U;
    if (idx == 16U) return 0x0F; /* IAT a cada 4 voltas */
    switch (idx % 4U) {
        case 0U: return 0x0B; /* MAP */
        case 1U: return 0x0C; /* RPM */
        case 2U: return 0x0D; /* SPEED */
        case 3U: return 0x11; /* TPS */
        default: return 0x0B;
    }
}

float obd_reader_calc_civic_fuel_flow(float map_kpa, float rpm, float iat_c)
{
    if (rpm <= 100.0f || map_kpa <= 0.0f) {
        return 0.0f;
    }
    float temp_k = iat_c + 273.15f;
    if (temp_k < 200.0f) {
        temp_k = 298.15f;
    }
    float m_ar = (map_kpa * rpm * 1.275f) / (34446.0f * temp_k);
    float m_comb = m_ar / 13.2f;
    return m_comb / 0.75f;
}

float obd_reader_calc_inst_consumption(float speed_kmh, float rpm, float fuel_flow_l_s)
{
    if (rpm <= 100.0f || speed_kmh <= 0.0f) {
        return 0.0f;
    }
    if (fuel_flow_l_s <= 0.0f) {
        return 99.9f;
    }
    float inst = speed_kmh / (fuel_flow_l_s * 3600.0f);
    if (inst > 99.9f) inst = 99.9f;
    if (inst < 0.0f) inst = 0.0f;
    return inst;
}

static void ensure_eff_inited(void)
{
    if (!s_eff_inited) {
        eff_tracker_init(&s_real_eff);
        eff_sim_init(&s_sim_eff);
        eff_sim_step(&s_sim_eff, 0.0f, &s_sim_eff_snap, &s_sim_speed_kmh);
        s_eff_inited = true;
    }
}

static void set_car_state_with_reason(car_state_t state, const char *reason);

static void process_response_line(const char *response)
{
    char clean[OBD_RX_BUF_SIZE];
    int clen = 0;
    for (int i = 0; response[i] != '\0' && clen < OBD_RX_BUF_SIZE - 1; i++) {
        if (response[i] != ' ' && response[i] != '\r' && response[i] != '\n' && response[i] != '>') {
            clean[clen++] = response[i];
        }
    }
    clean[clen] = '\0';
    if (clean[0] == '\0') {
        return;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    {
        size_t rlen = strlen(clean);
        if (rlen >= sizeof(s_last_rsp_str)) {
            rlen = sizeof(s_last_rsp_str) - 1U;
        }
        memcpy(s_last_rsp_str, clean, rlen);
        s_last_rsp_str[rlen] = '\0';
    }
#endif
    if (obd_reader_is_elm_error(clean)) {
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
        uint32_t now = obd_now_ms();
        bool expected_off_err = (s_car_state == CAR_STATE_OFF) &&
                                (strstr(clean, "UNABLETOCONNECT") != NULL ||
                                 strstr(clean, "NODATA") != NULL);
        uint32_t min_interval_ms = expected_off_err ? 300000U : 10000U;
        if ((!expected_off_err && strcmp(clean, s_last_err_str) != 0) ||
            s_last_err_log_ms == 0U || (uint32_t)(now - s_last_err_log_ms) >= min_interval_ms) {
            size_t elen = strlen(clean);
            if (elen >= sizeof(s_last_err_str)) {
                elen = sizeof(s_last_err_str) - 1U;
            }
            memcpy(s_last_err_str, clean, elen);
            s_last_err_str[elen] = '\0';
            s_last_err_log_ms = now;
            ESP_LOGW(TAG, "ELM327 err [init=%d car=%d]: '%s'",
                     (int)s_init_state, (int)s_car_state, clean);
        }
#endif
        return;
    }

    const char *payload = find_businit_obd_payload(clean);
    if (payload == NULL) {
        payload = clean;
    }

    if (strncmp(payload, "41", 2) == 0) {
        lock_obd();
        s_last_ecu_ms = obd_now_ms();
        unlock_obd();
        set_car_state_with_reason(CAR_STATE_ON, "ecu_41_rx");

        uint32_t mask = 0U;
        if (obd_reader_parse_pid_00_mask(payload, &mask)) {
            obd_reader_apply_pid_00_mask(mask);
            ESP_LOGI(TAG, "PID 0100 mask decoded: 0x%08lX", (unsigned long)mask);
            return;
        }
    }

    obd_decoded_pid_t d;
    if (!obd_reader_decode_clean_response(payload, s_voltage_offset_v, &d) || !d.valid) {
        return;
    }

    if (d.is_voltage) {
        lock_obd();
        s_real.voltage = d.value;
        unlock_obd();
        obd_logger_write_row("ATRV", "Voltagem da bateria", d.value, "V");
        return;
    }

    lock_obd();
    switch (d.pid) {
        case 0x05: s_real.coolant_temp = d.value; unlock_obd();
                   obd_logger_write_row("05", "Temperatura do fluido de arrefecimento", d.value, "oC"); break;
        case 0x11: s_real.throttle = d.value; s_real.throttle_valid = true; unlock_obd();
                   obd_logger_write_row("11", "Posicao da borboleta de admissao", d.value, "%"); break;
        case 0x0B: s_real.map = d.value; unlock_obd();
                   obd_logger_write_row("0B", "Pressao absoluta do coletor de admissao", d.value, "kPa"); break;
        case 0x0C: s_real.rpm = d.value; unlock_obd();
                   obd_logger_write_row("0C", "Giro do Motor (RPM)", d.value, "rpm"); break;
        case 0x0F: s_real.iat = d.value; unlock_obd();
                   obd_logger_write_row("0F", "Temperatura do ar de admissao", d.value, "oC"); break;
        case 0x0D: s_real.speed_obd = d.value; unlock_obd();
                   obd_logger_write_row("0D", "Velocidade do veiculo", d.value, "km/h"); break;
        case 0x01: unlock_obd();
                   obd_logger_write_row("01", "DTCs e Status de Monitores", d.value, "DTCs"); break;
        case 0x03: unlock_obd();
                   obd_logger_write_row("03", "Status do Sistema de Combustivel", d.value, "status"); break;
        case 0x04: unlock_obd();
                   obd_logger_write_row("04", "Carga Calculada do Motor", d.value, "%"); break;
        case 0x06: unlock_obd();
                   obd_logger_write_row("06", "Ajuste de Combustivel de Curto Prazo (Banco 1)", d.value, "%"); break;
        case 0x07: unlock_obd();
                   obd_logger_write_row("07", "Ajuste de Combustivel de Longo Prazo (Banco 1)", d.value, "%"); break;
        case 0x0E: unlock_obd();
                   obd_logger_write_row("0E", "Avanco de Ignicao", d.value, "o"); break;
        case 0x15: unlock_obd();
                   obd_logger_write_row("15", "Tensao do Sensor de Oxigenio (Banco 1)", d.value, "V"); break;
        case 0x1C: unlock_obd();
                   obd_logger_write_row("1C", "Conformidade com Padroes OBD", d.value, "codigo"); break;
        default: unlock_obd(); break;
    }
}

static void init_sim_values(void)
{
    s_sim.iat = 38.0f;
    s_sim.coolant_temp = 89.0f;
    s_sim.voltage = 14.1f;
    s_sim.fuel_cons = 12.4f;
    s_sim.map = 42.0f;
    s_sim.rpm = 2200.0f;
    s_sim.speed_obd = 48.0f;
    s_sim.throttle = 15.0f;
    s_sim.throttle_valid = true;
    s_sim.is_obd_device = true;
    s_sim_temp_trend = 0.6f;
    s_sim_volt_trend = 0.08f;
    s_sim_iat_trend = 0.5f;
    s_sim_raw_cons = 12.4f;
    s_sim_acc_ms = 0U;
}

static void step_sim_values(uint32_t dt_ms)
{
    ensure_eff_inited();
    float dt_s = (float)dt_ms / 1000.0f;
    if (dt_s <= 0.0f) return;

    eff_sim_step(&s_sim_eff, dt_s, &s_sim_eff_snap, &s_sim_speed_kmh);

    s_sim_acc_ms += dt_ms;
    if (s_sim_acc_ms >= 250U) {
        s_sim_acc_ms = 0U;
        s_sim.iat += s_sim_iat_trend;
        if (s_sim.iat > 68.0f) { s_sim.iat = 68.0f; s_sim_iat_trend = -0.5f; }
        else if (s_sim.iat < 20.0f) { s_sim.iat = 20.0f; s_sim_iat_trend = 0.5f; }

        s_sim.coolant_temp += s_sim_temp_trend;
        if (s_sim.coolant_temp > 106.0f) { s_sim.coolant_temp = 106.0f; s_sim_temp_trend = -0.8f; }
        else if (s_sim.coolant_temp < 62.0f) { s_sim.coolant_temp = 62.0f; s_sim_temp_trend = 0.8f; }

        s_sim.voltage += s_sim_volt_trend;
        if (s_sim.voltage > 15.2f) { s_sim.voltage = 15.2f; s_sim_volt_trend = -0.1f; }
        else if (s_sim.voltage < 11.2f) { s_sim.voltage = 11.2f; s_sim_volt_trend = 0.1f; }

        s_sim.fuel_cons = s_sim_eff_snap.kml_10s;
        s_sim.speed_obd = s_sim_speed_kmh;
        s_sim.throttle = s_sim_eff_snap.throttle_pct;
        s_sim.throttle_valid = true;
    }
}

static void on_ble_obd_connected(const uint8_t mac[6])
{
    (void)mac;
    lock_obd();
    s_connected = true;
    s_real.is_obd_device = true;
    s_init_state = OBD_INIT_ATZ;
    s_awaiting_rsp = false;
    s_rx_len = 0;
    s_rx_buf[0] = '\0';
    memset(s_cons_buf, 0, sizeof(s_cons_buf));
    s_cons_idx = 0;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_off_probe_ms = 0U;
    s_off_probe_step = 0U;
    s_off_comm_fail_streak = 0U;
#endif
    for (int i = 0; i < OBD_PIDS_COUNT; i++) {
        s_obd_pids[i].supported = false;
    }
    unlock_obd();
    ESP_LOGI(TAG, "OBD2 adapter connected");
}

static void on_ble_obd_ready(void)
{
    lock_obd();
    s_init_state = OBD_INIT_ATZ;
    s_awaiting_rsp = false;
    unlock_obd();
    ESP_LOGI(TAG, "OBD2 GATT ready -> starting ELM327 init sequence");
}

static void on_ble_obd_disconnected(void)
{
    set_car_state_with_reason(CAR_STATE_OFF, "ble_disconnect");
    lock_obd();
    s_connected = false;
    s_init_state = OBD_INIT_IDLE;
    s_awaiting_rsp = false;
    s_rx_len = 0;
    s_rx_buf[0] = '\0';
    memset(&s_real, 0, sizeof(s_real));
    memset(s_cons_buf, 0, sizeof(s_cons_buf));
    s_cons_idx = 0;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_off_probe_ms = 0U;
    s_off_probe_step = 0U;
    s_off_comm_fail_streak = 0U;
#endif
    restore_default_civic_pids();
    eff_tracker_update(&s_real_eff, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false);
    unlock_obd();
    ESP_LOGI(TAG, "OBD2 adapter disconnected");
}

static void on_ble_obd_notify(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) return;
    char frame[OBD_RX_BUF_SIZE];
    for (size_t i = 0; i < len; i++) {
        char c = (char)data[i];
        bool ready = false;
        lock_obd();
        if (s_rx_len < OBD_RX_BUF_SIZE - 1) {
            s_rx_buf[s_rx_len++] = c;
            s_rx_buf[s_rx_len] = '\0';
            if (c == '>') {
                memcpy(frame, s_rx_buf, (size_t)s_rx_len + 1);
                s_rx_len = 0;
                s_rx_buf[0] = '\0';
                ready = true;
            }
        } else {
            s_rx_len = 0;
            s_rx_buf[0] = '\0';
        }
        unlock_obd();

        if (ready) {
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
            if (s_rx_queue != NULL) {
                (void)xQueueSend(s_rx_queue, frame, 0);
            }
#else
            process_response_line(frame);
#endif
        }
    }
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static void send_obd_cmd(const char *cmd)
{
    (void)ble_service_obd_write((const uint8_t *)cmd, strlen(cmd));
}

static void send_low_priority_pid(void)
{
    uint8_t pid = obd_reader_select_next_low_priority_pid();
    char cmd[12];
    snprintf(cmd, sizeof(cmd), "01%02X\r", (unsigned)pid);
    send_obd_cmd(cmd);
}

static void obd_task(void *arg)
{
    (void)arg;
    char frame[OBD_RX_BUF_SIZE];
#if defined(CONFIG_ESP_TASK_WDT_EN)
    (void)esp_task_wdt_add(NULL);
#endif

    while (!s_stop_req) {
#if defined(CONFIG_ESP_TASK_WDT_EN)
        (void)esp_task_wdt_reset();
#endif
        uint32_t now = obd_now_ms();

        while (s_rx_queue != NULL && xQueueReceive(s_rx_queue, frame, 0) == pdTRUE) {
            if (s_query_timeout_streak > 0U) {
                ESP_LOGI(TAG, "OBD2 query recovered after %lu timeouts",
                         (unsigned long)s_query_timeout_streak);
                s_query_timeout_streak = 0U;
            }
            s_off_comm_fail_streak = 0U;
            process_response_line(frame);
            lock_obd();
            uint32_t rx_now = obd_now_ms();
            s_awaiting_rsp = false;
            if (s_init_state == OBD_INIT_ATZ) s_init_state = OBD_INIT_ATE0;
            else if (s_init_state == OBD_INIT_ATE0) s_init_state = OBD_INIT_ATSP3;
            else if (s_init_state == OBD_INIT_ATSP3) s_init_state = OBD_INIT_PID00;
            else if (s_init_state == OBD_INIT_PID00) {
                s_settle_start_ms = rx_now;
                s_init_state = OBD_INIT_SETTLE;
            }
            unlock_obd();
        }

        /* Refresh timestamp after draining RX so s_last_ecu_ms is never ahead of now */
        now = obd_now_ms();

        if (s_sim_mode && (s_last_sim_notify_ms == 0U || (int32_t)(now - s_last_sim_notify_ms) >= 500)) {
            s_last_sim_notify_ms = now;
            char csv[96];
            if (obd_reader_format_phone_csv(csv, sizeof(csv)) > 0) {
                (void)phone_sync_notify_obd(csv);
            }
        }

        if (!ble_service_obd_is_ready()) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        uint32_t last_ecu = 0U;
        lock_obd();
        last_ecu = s_last_ecu_ms;
        unlock_obd();
        if (s_car_state == CAR_STATE_ON && last_ecu != 0U && (int32_t)(now - last_ecu) > 10000) {
            set_car_state_with_reason(CAR_STATE_OFF, "ecu_timeout_10s");
        }

        switch (s_init_state) {
            case OBD_INIT_ATZ:
                if (!s_awaiting_rsp) {
                    s_awaiting_rsp = true; s_last_query_ms = now; send_obd_cmd("ATZ\r");
                } else if ((int32_t)(now - s_last_query_ms) > 4000) {
                    ESP_LOGW(TAG, "ELM327 init timeout: ATZ");
                    s_awaiting_rsp = false; s_init_state = OBD_INIT_ATE0;
                }
                break;
            case OBD_INIT_ATE0:
                if (!s_awaiting_rsp) {
                    s_awaiting_rsp = true; s_last_query_ms = now; send_obd_cmd("ATE0\r");
                } else if ((int32_t)(now - s_last_query_ms) > 3000) {
                    ESP_LOGW(TAG, "ELM327 init timeout: ATE0");
                    s_awaiting_rsp = false; s_init_state = OBD_INIT_ATSP3;
                }
                break;
            case OBD_INIT_ATSP3:
                if (!s_awaiting_rsp) {
                    s_awaiting_rsp = true; s_last_query_ms = now; send_obd_cmd("ATSP3\r");
                } else if ((int32_t)(now - s_last_query_ms) > 3000) {
                    ESP_LOGW(TAG, "ELM327 init timeout: ATSP3");
                    s_awaiting_rsp = false; s_init_state = OBD_INIT_PID00;
                }
                break;
            case OBD_INIT_PID00:
                if (!s_awaiting_rsp) {
                    s_awaiting_rsp = true; s_last_query_ms = now; send_obd_cmd("0100\r");
                } else if ((int32_t)(now - s_last_query_ms) > 3000) {
                    ESP_LOGW(TAG, "ELM327 init timeout: 0100 (using default Civic PIDs)");
                    restore_default_civic_pids();
                    s_awaiting_rsp = false; s_settle_start_ms = now; s_init_state = OBD_INIT_SETTLE;
                }
                break;
            case OBD_INIT_SETTLE:
                if ((int32_t)(now - s_settle_start_ms) >= 1000) {
                    s_init_state = OBD_INIT_READY;
                    s_awaiting_rsp = false;
                }
                break;
            case OBD_INIT_READY:
                if (s_car_state == CAR_STATE_OFF) {
                    /* Standby leve em car=OFF: sonda apenas 0100 e ATRV a cada 10 s */
                    if (s_awaiting_rsp) {
                        if ((int32_t)(now - s_last_query_ms) > 3000) {
                            s_off_comm_fail_streak++;
                            s_awaiting_rsp = false;
                            s_off_probe_ms = now;
                            if (s_off_comm_fail_streak >= 3U) {
                                ESP_LOGW(TAG, "OBD2 re-init (elm327 unresponsive x%u, car=OFF volt=%.2fV)",
                                         (unsigned)s_off_comm_fail_streak, (double)s_real.voltage);
                                s_off_comm_fail_streak = 0U;
                                s_off_probe_step = 0U;
                                s_init_state = OBD_INIT_ATZ;
                            }
                        }
                    } else if (s_off_probe_step == 1U) {
                        s_awaiting_rsp = true;
                        s_last_query_ms = now;
                        s_off_probe_step = 0U;
                        s_off_probe_ms = now;
                        send_obd_cmd("ATRV\r");
                    } else if (s_off_probe_ms == 0U || (int32_t)(now - s_off_probe_ms) >= 10000) {
                        s_awaiting_rsp = true;
                        s_last_query_ms = now;
                        s_off_probe_step = 1U;
                        send_obd_cmd("0100\r");
                    }

                    if (s_last_cons_ms == 0U || (int32_t)(now - s_last_cons_ms) >= 500) {
                        s_last_cons_ms = now;
                        char csv[96];
                        if (obd_reader_format_phone_csv(csv, sizeof(csv)) > 0) {
                            (void)phone_sync_notify_obd(csv);
                        }
                    }
                    break;
                }

                if (!s_awaiting_rsp || (int32_t)(now - s_last_query_ms) > 2000) {
                    if (s_awaiting_rsp) {
                        s_query_timeout_streak++;
                        if (s_query_timeout_streak == 1U || (s_query_timeout_streak % 5U) == 0U) {
                            ESP_LOGW(TAG, "OBD2 query timeout (streak=%lu q=%d car=%d last_rsp='%s')",
                                     (unsigned long)s_query_timeout_streak, (int)s_query_idx,
                                     (int)s_car_state, s_last_rsp_str);
                        }
                    }
                    if (s_awaiting_rsp && !s_last_query_prio) {
                        s_query_idx = (obd_query_state_t)((s_query_idx + 1) % 8);
                    }
                    obd_query_state_t q = s_query_idx;
                    s_last_query_prio = false;
                    if (s_priority != OBD_PRIORITY_NONE) {
                        if (s_prio_alt_tick) {
                            if (s_priority == OBD_PRIORITY_IAT) { q = QUERY_IAT; s_last_query_prio = true; }
                            else if (s_priority == OBD_PRIORITY_VOLTAGE) { q = QUERY_VOLTAGE; s_last_query_prio = true; }
                            else if (s_priority == OBD_PRIORITY_COOLANT) { q = QUERY_COOLANT; s_last_query_prio = true; }
                            else if (s_priority == OBD_PRIORITY_CONSUMPTION) {
                                uint8_t pid = obd_reader_select_consumption_priority_pid(s_cons_prio_step++);
                                q = (pid == 0x0B) ? QUERY_MAP : (pid == 0x0C) ? QUERY_RPM :
                                    (pid == 0x0D) ? QUERY_SPEED : (pid == 0x11) ? QUERY_THROTTLE : QUERY_IAT;
                                s_last_query_prio = true;
                            }
                        }
                        s_prio_alt_tick = !s_prio_alt_tick;
                    }
                    if (!s_last_query_prio) {
                        s_query_idx = (obd_query_state_t)((s_query_idx + 1) % 8);
                    }
                    s_awaiting_rsp = true;
                    s_last_query_ms = now;
                    switch (q) {
                        case QUERY_COOLANT:  send_obd_cmd("0105\r"); break;
                        case QUERY_THROTTLE: send_obd_cmd("0111\r"); break;
                        case QUERY_VOLTAGE:  send_obd_cmd("ATRV\r"); break;
                        case QUERY_MAP:      send_obd_cmd("010B\r"); break;
                        case QUERY_RPM:      send_obd_cmd("010C\r"); break;
                        case QUERY_IAT:      send_obd_cmd("010F\r"); break;
                        case QUERY_SPEED:    send_obd_cmd("010D\r"); break;
                        default:             send_low_priority_pid(); break;
                    }
                }

                if (s_last_cons_ms == 0U || (int32_t)(now - s_last_cons_ms) >= 500) {
                    float dt_s = (s_last_cons_ms == 0U) ? 0.5f : (float)(now - s_last_cons_ms) / 1000.0f;
                    if (dt_s < 0.05f) dt_s = 0.05f;
                    if (dt_s > 2.0f) dt_s = 2.0f;
                    s_last_cons_ms = now;

                    lock_obd();
                    float flow = obd_reader_calc_civic_fuel_flow(s_real.map, s_real.rpm, s_real.iat);
                    float inst = obd_reader_calc_inst_consumption(s_real.speed_obd, s_real.rpm, flow);
                    s_cons_buf[s_cons_idx] = inst;
                    s_cons_idx = (s_cons_idx + 1) % OBD_CONSUMPTION_SAMPLES;
                    float sum = 0.0f;
                    for (int i = 0; i < OBD_CONSUMPTION_SAMPLES; i++) sum += s_cons_buf[i];
                    s_real.fuel_cons = sum / (float)OBD_CONSUMPTION_SAMPLES;
                    eff_tracker_update(&s_real_eff, dt_s, s_real.speed_obd, flow, s_real.fuel_cons,
                                       s_real.throttle, s_real.throttle_valid,
                                       s_connected && s_real.is_obd_device);
                    unlock_obd();

                    char csv[96];
                    if (obd_reader_format_phone_csv(csv, sizeof(csv)) > 0) {
                        (void)phone_sync_notify_obd(csv);
                    }
                }
                break;
            default:
                break;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

#if defined(CONFIG_ESP_TASK_WDT_EN)
    (void)esp_task_wdt_delete(NULL);
#endif
    s_task_handle = NULL;
    vTaskDelete(NULL);
}
#endif

bool obd_reader_start(const uint8_t target_mac[6], uint32_t passkey, float voltage_offset_v)
{
    if (s_running) {
        return true;
    }
    lock_obd();
    ensure_eff_inited();
    s_voltage_offset_v = voltage_offset_v;
    s_sim_mode = false;
    s_connected = false;
    s_priority = OBD_PRIORITY_NONE;
    s_car_state = CAR_STATE_OFF;
    memset(&s_real, 0, sizeof(s_real));
    memset(s_cons_buf, 0, sizeof(s_cons_buf));
    s_cons_idx = 0;
    init_sim_values();
    s_rx_len = 0;
    s_rx_buf[0] = '\0';
    s_init_state = OBD_INIT_IDLE;
    s_awaiting_rsp = false;
    s_last_cons_ms = 0U;
    s_last_sim_notify_ms = 0U;
    s_last_ecu_ms = 0U;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_off_probe_ms = 0U;
    s_off_probe_step = 0U;
    s_off_comm_fail_streak = 0U;
    s_last_err_log_ms = 0U;
    s_query_timeout_streak = 0U;
    s_last_err_str[0] = '\0';
    s_last_rsp_str[0] = '\0';
#endif
    s_low_prio_idx = -1;
    restore_default_civic_pids();
    s_running = true;
    unlock_obd();

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_stop_req = false;
    if (s_rx_queue == NULL) {
        s_rx_queue = xQueueCreate(4, OBD_RX_BUF_SIZE);
    }
    (void)xTaskCreate(obd_task, "obd_reader", 4096, NULL, 5, &s_task_handle);
#endif

    ble_obd_config_t cfg = {
        .passkey = passkey,
        .on_obd_connected = on_ble_obd_connected,
        .on_obd_ready = on_ble_obd_ready,
        .on_obd_disconnected = on_ble_obd_disconnected,
        .on_obd_notify = on_ble_obd_notify,
    };
    if (target_mac != NULL) {
        memcpy(cfg.target_mac, target_mac, 6);
    }
    (void)ble_service_obd_start(&cfg);
    return true;
}

void obd_reader_stop(void)
{
    if (!s_running) {
        return;
    }
    ble_service_obd_stop();
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_stop_req = true;
    int wait_ms = 0;
    while (s_task_handle != NULL && wait_ms < 2000) {
        vTaskDelay(pdMS_TO_TICKS(20));
        wait_ms += 20;
    }
    if (s_rx_queue != NULL) {
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
    }
#endif
    lock_obd();
    s_running = false;
    s_connected = false;
    s_sim_mode = false;
    s_car_state = CAR_STATE_OFF;
    s_priority = OBD_PRIORITY_NONE;
    unlock_obd();
}

bool obd_reader_is_running(void) { return s_running; }

void obd_reader_set_voltage_offset(float offset_v)
{
    lock_obd();
    s_voltage_offset_v = offset_v;
    unlock_obd();
}

float obd_reader_get_voltage_offset(void) { return s_voltage_offset_v; }

void obd_reader_set_priority(obd_priority_t priority)
{
    lock_obd();
    s_priority = priority;
    unlock_obd();
}

obd_priority_t obd_reader_get_priority(void) { return s_priority; }

void obd_reader_set_sim_mode(bool enabled)
{
    lock_obd();
    ensure_eff_inited();
    s_sim_mode = enabled;
    if (enabled) {
        init_sim_values();
        eff_sim_init(&s_sim_eff);
        eff_sim_step(&s_sim_eff, 0.0f, &s_sim_eff_snap, &s_sim_speed_kmh);
    }
    unlock_obd();
}

bool obd_reader_is_sim_mode(void) { return s_sim_mode; }

void obd_reader_reset_trip(void)
{
    lock_obd();
    ensure_eff_inited();
    eff_tracker_reset_trip(&s_real_eff);
    eff_tracker_reset_trip(&s_sim_eff.tracker);
    unlock_obd();
}

car_state_t obd_reader_get_car_state(void) { return s_car_state; }

static void set_car_state_with_reason(car_state_t state, const char *reason)
{
    lock_obd();
    if (s_car_state == state) {
        unlock_obd();
        return;
    }
    car_state_t prev = s_car_state;
    s_car_state = state;
    bool sim_active = s_sim_mode;
    float volt = s_real.voltage;
    float rpm = s_real.rpm;
    int init_st = (int)s_init_state;
    uint32_t last_ecu = s_last_ecu_ms;
    if (state == CAR_STATE_ON) {
        ensure_eff_inited();
        eff_tracker_reset_trip(&s_real_eff);
    }
    unlock_obd();

    uint32_t now = obd_now_ms();
    uint32_t ecu_age = (last_ecu != 0U && now >= last_ecu) ? (now - last_ecu) : 0U;
    ESP_LOGI(TAG, "CAR_STATE: %s -> %s (reason=%s ecu_age=%lu ms init=%d volt=%.2fV rpm=%.0f)",
             (prev == CAR_STATE_ON) ? "ON" : "OFF",
             (state == CAR_STATE_ON) ? "ON" : "OFF",
             (reason != NULL) ? reason : "unknown",
             (unsigned long)ecu_age, init_st, (double)volt, (double)rpm);

    obd_logger_clear_active_file();

    if (state == CAR_STATE_ON) {
        if (!sim_active) {
            ESP_LOGI(TAG, "Car turned ON -> triggering Android companion wake");
            (void)phone_sync_trigger_wake();
        }
    } else {
        time_t t_now = time(NULL);
        if (t_now >= (time_t)1767225600) {
            (void)system_config_save_last_epoch((uint32_t)t_now);
        }
        obd_logger_trigger_pending_uploads();
    }
}

void obd_reader_set_car_state(car_state_t state)
{
    set_car_state_with_reason(state, "api");
}

int obd_reader_get_stack_hwm_bytes(void)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (s_task_handle == NULL) {
        return -1;
    }
    return (int)(uxTaskGetStackHighWaterMark(s_task_handle) * sizeof(StackType_t));
#else
    return -1;
#endif
}

bool obd_reader_is_connected(void) { return s_connected; }

void obd_reader_get_data(obd_data_t *out_data)
{
    if (out_data == NULL) return;
    lock_obd();
    if (s_sim_mode) {
        *out_data = s_sim;
    } else if (s_connected) {
        *out_data = s_real;
    } else {
        memset(out_data, 0, sizeof(*out_data));
    }
    unlock_obd();
}

void obd_reader_get_efficiency_snapshot(eff_snapshot_t *out_snap)
{
    if (out_snap == NULL) return;
    lock_obd();
    ensure_eff_inited();
    if (s_sim_mode) {
        *out_snap = s_sim_eff_snap;
    } else {
        eff_tracker_get_snapshot(&s_real_eff, out_snap);
    }
    unlock_obd();
}

bool obd_reader_get_display_speed(float *out_kmh)
{
    if (s_sim_mode) {
        if (out_kmh != NULL) *out_kmh = s_sim_speed_kmh;
        return true;
    }
    return phone_sync_get_speed_now(out_kmh);
}

int obd_reader_format_phone_csv(char *out_buf, size_t max_len)
{
    if (out_buf == NULL || max_len == 0) return 0;
    obd_data_t d;
    obd_reader_get_data(&d);
    float spd = 0.0f;
    (void)obd_reader_get_display_speed(&spd);
    return snprintf(out_buf, max_len, "%.2f,%.1f,%.1f,%.1f,%.1f,%.1f",
                    d.fuel_cons, d.voltage, d.coolant_temp, d.iat, d.map, spd);
}

void obd_reader_tick(uint32_t dt_ms)
{
    if (!s_running || !s_sim_mode) {
        return;
    }
    lock_obd();
    step_sim_values(dt_ms);
    unlock_obd();
}

void obd_reader_inject_response_for_test(const char *raw_response)
{
    if (raw_response != NULL) {
        process_response_line(raw_response);
    }
}

void obd_reader_reset_for_test(void)
{
    s_running = false;
    s_connected = false;
    s_sim_mode = false;
    s_priority = OBD_PRIORITY_NONE;
    s_car_state = CAR_STATE_OFF;
    s_voltage_offset_v = 0.0f;
    memset(&s_real, 0, sizeof(s_real));
    memset(&s_sim, 0, sizeof(s_sim));
    memset(s_cons_buf, 0, sizeof(s_cons_buf));
    s_cons_idx = 0;
    s_eff_inited = false;
    ensure_eff_inited();
    s_rx_len = 0;
    s_rx_buf[0] = '\0';
    s_init_state = OBD_INIT_IDLE;
    s_awaiting_rsp = false;
    s_last_query_ms = 0U;
    s_last_ecu_ms = 0U;
    s_last_cons_ms = 0U;
    s_last_sim_notify_ms = 0U;
    s_low_prio_idx = -1;
    restore_default_civic_pids();
}
