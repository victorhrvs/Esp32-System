#include "sdkconfig.h"
#if CONFIG_SYSTEM_HEADLESS_BENCH

#include "supermini_bench.h"
#include "supermini_bench_proto.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"

#include "bsp_button.h"
#include "system_hal.h"
#include "ota_service.h"
#include "ble_service.h"
#include "phone_sync.h"

static const char *TAG = "supermini_bench";

typedef enum {
    BENCH_MODE_BLE = 0,
    BENCH_MODE_OTA,
    BENCH_MODE_LOGS,
} bench_mode_t;

typedef struct {
    char line[160];
} bench_cli_msg_t;

static bench_mode_t s_mode = BENCH_MODE_BLE;
static bool s_sim_enabled = true;
static uint32_t s_sim_step = 0U;
static uint32_t s_last_sim_tx_ms = 0U;
static char s_bridge_csv[96] = "";
static uint32_t s_bridge_csv_ms = 0U;
static QueueHandle_t s_cli_queue = NULL;

static uint32_t bench_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static const char *mode_name(bench_mode_t m)
{
    switch (m) {
        case BENCH_MODE_BLE:  return "ble";
        case BENCH_MODE_OTA:  return "ota";
        case BENCH_MODE_LOGS: return "logs";
        default:              return "unknown";
    }
}

static const char *ota_state_name(ota_state_t st)
{
    switch (st) {
        case OTA_STATE_READY:      return "READY";
        case OTA_STATE_UPLOADING:  return "UPLOADING";
        case OTA_STATE_SUCCESS:    return "SUCCESS";
        case OTA_STATE_ERROR:      return "ERROR";
        case OTA_STATE_LOCKED:     return "LOCKED";
        case OTA_STATE_EXPIRED:    return "EXPIRED";
        case OTA_STATE_LOG_ACTIVE: return "LOG_ACTIVE";
        default:                   return "IDLE";
    }
}

static const char *gps_status_name(phone_gps_status_t st)
{
    switch (st) {
        case PHONE_GPS_VALID:            return "VALID";
        case PHONE_GPS_CONNECTED_NO_FIX: return "CONNECTED_NO_FIX";
        default:                         return "DISCONNECTED";
    }
}

static void emit_bridge_line(const char *line)
{
    if (line != NULL && line[0] != '\0') {
        fputs(line, stdout);
        fflush(stdout);
    }
}

static void emit_bridge_state(void)
{
    char line[96];
    (void)bench_proto_format_state(mode_name(s_mode),
                                   phone_sync_is_connected(),
                                   s_sim_enabled,
                                   line, sizeof(line));
    emit_bridge_line(line);
}

static void print_help(void)
{
    ESP_LOGI(TAG, "Comandos seriais:");
    ESP_LOGI(TAG, "  help / ?        - Mostra esta ajuda");
    ESP_LOGI(TAG, "  status          - Estado BLE/Android/GPS/OTA (@BRIDGE STATE)");
    ESP_LOGI(TAG, "  wake            - Dispara CAR_ON (0xFF54 + Service Data 0xFF50)");
    ESP_LOGI(TAG, "  sim on | off    - Liga/pausa envio OBD2 simulado (1 Hz)");
    ESP_LOGI(TAG, "  obd <csv>       - Envia CSV OBD2 imediato em 0xFF53");
    ESP_LOGI(TAG, "  ota             - Alterna para modo Wi-Fi OTA (libera BLE)");
    ESP_LOGI(TAG, "  ble             - Alterna para modo BLE Android (libera Wi-Fi)");
    ESP_LOGI(TAG, "  Botao BOOT      - Alterna BLE Android <-> Wi-Fi OTA");
}

static void print_ota_creds(const char *mode_label)
{
    ota_status_t st;
    ota_service_get_status(&st);
    const char *ip = (st.creds.ip[0] != '\0') ? st.creds.ip : OTA_SOFTAP_IP;
    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, " [SUPERMINI BENCH] %s", mode_label);
    ESP_LOGI(TAG, " SSID  : %s", st.creds.ssid);
    ESP_LOGI(TAG, " PASS  : %s", st.creds.password);
    ESP_LOGI(TAG, " PIN   : %s", st.creds.pin);
    ESP_LOGI(TAG, " URL   : http://%s", ip);
    ESP_LOGI(TAG, " CLI   : .\\tools\\ota.ps1 -SuperMini -Ssid \"%s\" -Pass \"%s\" -Pin \"%s\"",
             st.creds.ssid, st.creds.password, st.creds.pin);
    ESP_LOGI(TAG, "================================================");
}

static int bench_telemetry_provider(char *buf, size_t max_len)
{
    if (buf == NULL || max_len == 0) {
        return 0;
    }
    uint32_t now = bench_now_ms();
    if (s_bridge_csv[0] != '\0' && (uint32_t)(now - s_bridge_csv_ms) <= 5000U) {
        int n = snprintf(buf, max_len, "%s", s_bridge_csv);
        return (n > 0) ? n : 0;
    }
    float gps_spd = -1.0f;
    float tmp = 0.0f;
    if (phone_sync_get_speed_now(&tmp)) {
        gps_spd = tmp;
    }
    return (int)bench_proto_format_sim_obd_csv(s_sim_step, gps_spd, buf, max_len);
}

static void on_phone_conn(bool connected)
{
    ESP_LOGI(TAG, "Android %s", connected ? "CONECTADO" : "DESCONECTADO");
    char line[64];
    (void)bench_proto_format_conn(connected, line, sizeof(line));
    emit_bridge_line(line);
    emit_bridge_state();
}

static void on_phone_time(uint32_t epoch_sec)
{
    ESP_LOGI(TAG, "Relogio sincronizado pelo Android: %lu", (unsigned long)epoch_sec);
    char line[64];
    (void)bench_proto_format_time(epoch_sec, line, sizeof(line));
    emit_bridge_line(line);
}

static void on_phone_gps(const char *raw_payload, phone_gps_status_t status, float speed_kmh)
{
    ESP_LOGI(TAG, "GPS Android [%s] speed=%.1f km/h raw=%s",
             gps_status_name(status),
             (double)speed_kmh,
             raw_payload != NULL ? raw_payload : "");
    char line[128];
    (void)bench_proto_format_gps(raw_payload, line, sizeof(line));
    emit_bridge_line(line);
}

static const phone_sync_observer_t s_ps_observer = {
    .on_connection_changed = on_phone_conn,
    .on_time_sync = on_phone_time,
    .on_gps_payload = on_phone_gps,
};

static void enter_ble_mode(void)
{
    if (ota_service_is_busy()) {
        ESP_LOGW(TAG, "OTA em andamento; nao e possivel trocar para BLE agora");
        return;
    }
    ota_service_stop_log_session();
    ota_service_stop_ota();

    phone_sync_register_observer(&s_ps_observer);
    phone_sync_register_telemetry_provider(bench_telemetry_provider);
    if (!phone_sync_is_active()) {
        if (!phone_sync_acquire()) {
            ESP_LOGE(TAG, "Falha ao iniciar phone_sync / BLE Android");
            return;
        }
    }
    s_mode = BENCH_MODE_BLE;
    s_last_sim_tx_ms = bench_now_ms();
    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, " [SUPERMINI BENCH] BLE Android READY");
    ESP_LOGI(TAG, " Nome  : ESP32C6-Scanner | GATT: 0xFF50..0xFF54");
    ESP_LOGI(TAG, " Sim   : %s (1 Hz ao conectar AutoMonitor)", s_sim_enabled ? "ON" : "OFF");
    ESP_LOGI(TAG, " BOOT  : clique curto alterna BLE <-> Wi-Fi OTA");
    ESP_LOGI(TAG, "================================================");
    emit_bridge_state();
}

static void enter_ota_mode(void)
{
    if (s_mode == BENCH_MODE_LOGS) {
        ota_service_stop_log_session();
    }
    if (phone_sync_is_active()) {
        phone_sync_register_observer(NULL);
        phone_sync_register_telemetry_provider(NULL);
        phone_sync_release();
    }
    s_bridge_csv[0] = '\0';
    if (ota_service_start_ota()) {
        s_mode = BENCH_MODE_OTA;
        print_ota_creds("OTA SoftAP READY (press BOOT for BLE Android)");
        emit_bridge_state();
    } else {
        ota_status_t st;
        ota_service_get_status(&st);
        ESP_LOGE(TAG, "Falha ao iniciar OTA SoftAP: %s", st.message);
    }
}

static void handle_status_cmd(void)
{
    char lat[32] = "";
    char lon[32] = "";
    (void)phone_sync_get_coords(lat, sizeof(lat), lon, sizeof(lon));
    float spd = 0.0f;
    bool spd_ok = phone_sync_get_speed_now(&spd);
    phone_gps_status_t gst = phone_sync_get_gps_status_now();
    time_t now = time(NULL);

    ESP_LOGI(TAG, "STATUS mode=%s android=%d gps=%s spd=%s%.1f lat=%s lon=%s sim=%d epoch=%ld",
             mode_name(s_mode),
             phone_sync_is_connected() ? 1 : 0,
             gps_status_name(gst),
             spd_ok ? "" : "~",
             (double)spd,
             lat[0] != '\0' ? lat : "-",
             lon[0] != '\0' ? lon : "-",
             s_sim_enabled ? 1 : 0,
             (long)now);
    emit_bridge_state();
}

static void process_cli_line(const char *line)
{
    char arg[128];
    bench_cmd_type_t cmd = bench_proto_parse_cmd(line, arg, sizeof(arg));
    switch (cmd) {
        case BENCH_CMD_NONE:
            break;
        case BENCH_CMD_HELP:
            print_help();
            break;
        case BENCH_CMD_STATUS:
            handle_status_cmd();
            break;
        case BENCH_CMD_WAKE:
            if (s_mode != BENCH_MODE_BLE) {
                ESP_LOGW(TAG, "Comando 'wake' exige modo BLE (digite 'ble' primeiro)");
            } else {
                bool ok = phone_sync_trigger_wake();
                ESP_LOGI(TAG, "Wake CAR_ON disparado: %s", ok ? "OK" : "FALHA");
            }
            break;
        case BENCH_CMD_SIM_ON:
            s_sim_enabled = true;
            ESP_LOGI(TAG, "Telemetria OBD2 simulada: ON");
            emit_bridge_state();
            break;
        case BENCH_CMD_SIM_OFF:
            s_sim_enabled = false;
            ESP_LOGI(TAG, "Telemetria OBD2 simulada: OFF");
            emit_bridge_state();
            break;
        case BENCH_CMD_OBD_CSV:
            snprintf(s_bridge_csv, sizeof(s_bridge_csv), "%.*s",
                     (int)(sizeof(s_bridge_csv) - 1U), arg);
            s_bridge_csv_ms = bench_now_ms();
            if (s_mode == BENCH_MODE_BLE && phone_sync_is_connected()) {
                (void)phone_sync_notify_obd(s_bridge_csv);
            }
            break;
        case BENCH_CMD_MODE_OTA:
            enter_ota_mode();
            break;
        case BENCH_CMD_MODE_BLE:
            enter_ble_mode();
            break;
        case BENCH_CMD_UNKNOWN:
        default:
            ESP_LOGW(TAG, "Comando desconhecido (digite 'help')");
            break;
    }
}

static void bench_cli_task(void *arg)
{
    (void)arg;
    bench_cli_msg_t msg;
    while (true) {
        if (fgets(msg.line, sizeof(msg.line), stdin) != NULL) {
            if (s_cli_queue != NULL) {
                (void)xQueueSend(s_cli_queue, &msg, pdMS_TO_TICKS(50));
            }
        } else {
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

static void bench_task(void *arg)
{
    (void)arg;
    (void)esp_task_wdt_add(NULL);

    ota_state_t last_ota_state = OTA_STATE_IDLE;
    uint8_t last_pct_bucket = 255U;

    while (true) {
        uint32_t t = bench_now_ms();
        ota_service_tick(t);
        ble_service_tick(t);

        bench_cli_msg_t msg;
        while (s_cli_queue != NULL && xQueueReceive(s_cli_queue, &msg, 0) == pdTRUE) {
            process_cli_line(msg.line);
        }

        if (bsp_button_poll_home_short_press(t)) {
            if (ota_service_is_busy()) {
                ESP_LOGW(TAG, "BOOT ignorado durante escrita OTA na Flash");
            } else if (s_mode == BENCH_MODE_BLE) {
                ESP_LOGI(TAG, "BOOT -> alternando para Wi-Fi OTA");
                enter_ota_mode();
            } else if (s_mode == BENCH_MODE_LOGS) {
                ESP_LOGI(TAG, "BOOT -> encerrando logs Wi-Fi e iniciando OTA");
                enter_ota_mode();
            } else {
                ESP_LOGI(TAG, "BOOT -> alternando para BLE Android");
                enter_ble_mode();
            }
        }

        if (s_mode == BENCH_MODE_BLE &&
            phone_sync_is_connected() &&
            s_sim_enabled &&
            (s_bridge_csv[0] == '\0' || (uint32_t)(t - s_bridge_csv_ms) > 3000U) &&
            (uint32_t)(t - s_last_sim_tx_ms) >= 1000U) {
            s_last_sim_tx_ms = t;
            float spd = -1.0f;
            float tmp = 0.0f;
            if (phone_sync_get_speed_now(&tmp)) {
                spd = tmp;
            }
            char csv[96];
            if (bench_proto_format_sim_obd_csv(s_sim_step++, spd, csv, sizeof(csv)) > 0) {
                (void)phone_sync_notify_obd(csv);
            }
        }

        if (s_mode == BENCH_MODE_OTA || s_mode == BENCH_MODE_LOGS) {
            ota_status_t st;
            ota_service_get_status(&st);
            if (st.state != last_ota_state) {
                ESP_LOGI(TAG, "OTA state: %s -> %s (%s)",
                         ota_state_name(last_ota_state),
                         ota_state_name(st.state),
                         st.message);
                last_ota_state = st.state;
                last_pct_bucket = 255U;
            } else if (st.state == OTA_STATE_UPLOADING) {
                uint8_t bucket = (uint8_t)(st.progress_pct / 10U);
                if (bucket != last_pct_bucket) {
                    last_pct_bucket = bucket;
                    ESP_LOGI(TAG, "OTA progress: %u%% (%u / %u KB)",
                             (unsigned)st.progress_pct,
                             (unsigned)(st.bytes_written / 1024U),
                             (unsigned)(st.total_bytes / 1024U));
                }
            }
        }

        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void supermini_bench_run(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "Booting ESP32-S3 SuperMini HEADLESS BENCH mode");
    ESP_LOGI(TAG, "Running partition: %s @ 0x%lx (size=%lu KB) | project=%s ver=%s",
             running != NULL ? running->label : "unknown",
             running != NULL ? (unsigned long)running->address : 0UL,
             running != NULL ? (unsigned long)(running->size / 1024U) : 0UL,
             desc->project_name,
             desc->version);

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    bool has_post_ota_log = ota_service_boot_prepare_log_capture();
    bsp_button_init();
    system_hal_init();

    (void)esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "OTA rollback cancelled (running=%s)",
             running != NULL ? running->label : "unknown");

    s_cli_queue = xQueueCreate(8, sizeof(bench_cli_msg_t));
    if (s_cli_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create CLI queue");
    }

    if (has_post_ota_log) {
        if (ota_service_boot_start_pending_log_server()) {
            s_mode = BENCH_MODE_LOGS;
            print_ota_creds("POST-OTA WIFI LOGS ACTIVE (press BOOT to enter OTA)");
            emit_bridge_state();
        } else {
            ESP_LOGE(TAG, "Failed to start post-OTA Wi-Fi log server; falling back to BLE");
            enter_ble_mode();
        }
    } else {
        enter_ble_mode();
    }

    print_help();

    if (xTaskCreate(bench_task, "bench_task", 5120, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create bench_task");
    }
    if (xTaskCreate(bench_cli_task, "bench_cli", 3072, NULL, 2, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create bench_cli");
    }
}

#endif /* CONFIG_SYSTEM_HEADLESS_BENCH */
