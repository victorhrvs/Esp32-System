#include "obd_logger.h"
#include "obd_reader.h"
#include "storage_service.h"
#include "wifi_service.h"
#include "ble_service.h"
#include "ota_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include <dirent.h>
#include <sys/stat.h>
#include <sys/unistd.h>
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

static const char *TAG = "obd_logger";
#endif

static bool s_running = false;
static char s_drive_url[256] = "";

obd_sd_action_t obd_logger_eval_storage_action(uint64_t free_bytes)
{
    uint64_t free_mb = free_bytes / (1024ULL * 1024ULL);
    if (free_mb < OBD_LOG_CLEANUP_CRITICAL_MB) {
        return OBD_SD_ACTION_CRITICAL_DELETE_PENDING;
    }
    if (free_mb < OBD_LOG_CLEANUP_LOW_MB) {
        return OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD;
    }
    return OBD_SD_ACTION_NONE;
}

size_t obd_logger_format_csv_row(uint32_t ts_epoch, const char *pid, const char *desc,
                                 float value, const char *unit, char *out_buf, size_t out_sz)
{
    if (out_buf == NULL || out_sz == 0) {
        return 0;
    }
    int n = snprintf(out_buf, out_sz, "%lu,%s,%s,%.2f,%s\n",
                     (unsigned long)ts_epoch,
                     pid != NULL ? pid : "",
                     desc != NULL ? desc : "",
                     value,
                     unit != NULL ? unit : "");
    if (n < 0) {
        out_buf[0] = '\0';
        return 0;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1) : (size_t)n;
}

bool obd_logger_build_synced_filename(const char *mount_point, uint32_t epoch_sec,
                                      char *out_path, size_t out_sz)
{
    if (mount_point == NULL || out_path == NULL || out_sz == 0 || epoch_sec < 1700000000U) {
        return false;
    }
    time_t t = (time_t)epoch_sec;
    struct tm tm_val;
#if defined(_WIN32)
    if (localtime_s(&tm_val, &t) != 0) return false;
#else
    if (localtime_r(&t, &tm_val) == NULL) return false;
#endif
    int n = snprintf(out_path, out_sz, "%s/obd_%04d%02d%02d_%02d%02d%02d.csv",
                     mount_point,
                     tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                     tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    return (n > 0 && (size_t)n < out_sz);
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

typedef enum {
    LOG_MSG_ROW = 0,
    LOG_MSG_TIME_SYNCED,
    LOG_MSG_UPLOAD,
} log_msg_type_t;

typedef struct {
    uint8_t type;
    char row[128];
} log_msg_t;

static QueueHandle_t s_queue = NULL;
static TaskHandle_t s_task = NULL;
static volatile bool s_stop_req = false;
static volatile bool s_uploading = false;
static char s_active_file[128] = "";

static bool is_valid_drive_url(void)
{
    return (s_drive_url[0] != '\0' &&
            strstr(s_drive_url, "YOUR_SCRIPT_ID") == NULL &&
            strstr(s_drive_url, "SUA_MACRO_AQUI") == NULL);
}

static bool has_suffix(const char *name, const char *suffix)
{
    size_t nl = strlen(name);
    size_t sl = strlen(suffix);
    return (nl >= sl && strcmp(name + (nl - sl), suffix) == 0);
}

static void cleanup_sd_files(obd_sd_action_t action)
{
    if (action == OBD_SD_ACTION_NONE || !storage_service_sdcard_is_mounted()) {
        return;
    }
    const char *mp = storage_service_sdcard_get_mount_point();
    if (!storage_service_sdcard_lock(2000)) {
        return;
    }
    DIR *dir = opendir(mp);
    if (dir != NULL) {
        struct dirent *ent;
        char path[288];
        while ((ent = readdir(dir)) != NULL) {
            if (has_suffix(ent->d_name, ".csv.uploaded")) {
                snprintf(path, sizeof(path), "%s/%s", mp, ent->d_name);
                (void)unlink(path);
            } else if (action == OBD_SD_ACTION_CRITICAL_DELETE_PENDING &&
                       has_suffix(ent->d_name, ".csv")) {
                snprintf(path, sizeof(path), "%s/%s", mp, ent->d_name);
                if (strcmp(path, s_active_file) != 0) {
                    (void)unlink(path);
                }
            }
        }
        closedir(dir);
    }
    storage_service_sdcard_unlock();
}

static esp_err_t perform_post_file(const char *path, const char *fname)
{
    if (!is_valid_drive_url()) {
        return ESP_FAIL;
    }
    if (!storage_service_sdcard_lock(3000)) {
        return ESP_FAIL;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        storage_service_sdcard_unlock();
        return ESP_FAIL;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 256 * 1024) {
        fclose(f);
        storage_service_sdcard_unlock();
        return ESP_FAIL;
    }
    char *buf = (char *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(f);
        storage_service_sdcard_unlock();
        return ESP_FAIL;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    storage_service_sdcard_unlock();
    if (rd != (size_t)sz) {
        free(buf);
        return ESP_FAIL;
    }

    char url[544];
    int url_len = snprintf(url, sizeof(url), "%s?filename=%s", s_drive_url, fname);
    if (url_len <= 0 || (size_t)url_len >= sizeof(url)) {
        free(buf);
        return ESP_FAIL;
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 25000,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        free(buf);
        return ESP_FAIL;
    }
    esp_http_client_set_header(cli, "Content-Type", "text/csv");
    esp_err_t err = esp_http_client_open(cli, (int)sz);
    if (err == ESP_OK) {
        int wr = esp_http_client_write(cli, buf, (int)sz);
        if (wr != (int)sz) err = ESP_FAIL;
    }
    int status = 0;
    if (err == ESP_OK && esp_http_client_fetch_headers(cli) >= 0) {
        status = esp_http_client_get_status_code(cli);
    } else {
        err = ESP_FAIL;
    }
    esp_http_client_cleanup(cli);
    free(buf);
    return (err == ESP_OK && (status == 200 || status == 201 || status == 302)) ? ESP_OK : ESP_FAIL;
}

static void upload_pending_logs(void)
{
    if (s_uploading || ota_service_is_busy() || !storage_service_sdcard_is_mounted() || !is_valid_drive_url()) {
        return;
    }
    s_uploading = true;
    ble_service_pause_scan_for_wifi();
    if (wifi_service_acquire()) {
        if (!ota_service_is_busy() && !wifi_service_is_softap_active() &&
            wifi_service_connect_known_networks(8000)) {
            const char *mp = storage_service_sdcard_get_mount_point();
            DIR *dir = opendir(mp);
            if (dir != NULL) {
                struct dirent *ent;
                while ((ent = readdir(dir)) != NULL && !s_stop_req && !ota_service_is_busy()) {
                    if (strncmp(ent->d_name, "obd_", 4) == 0 && has_suffix(ent->d_name, ".csv")) {
                        char path[288];
                        snprintf(path, sizeof(path), "%s/%s", mp, ent->d_name);
                        if (strcmp(path, s_active_file) == 0) continue;
                        if (perform_post_file(path, ent->d_name) == ESP_OK) {
                            char done_path[304];
                            snprintf(done_path, sizeof(done_path), "%s.uploaded", path);
                            if (storage_service_sdcard_lock(1000)) {
                                (void)rename(path, done_path);
                                storage_service_sdcard_unlock();
                            }
                            ESP_LOGI(TAG, "Uploaded %s", ent->d_name);
                        }
                    }
                }
                closedir(dir);
            }
            wifi_service_disconnect();
        }
        wifi_service_release();
    }
    ble_service_resume_scan_after_wifi();
    s_uploading = false;
}

static void ensure_active_file(void)
{
    if (s_active_file[0] != '\0' || !storage_service_sdcard_is_mounted()) {
        return;
    }
    const char *mp = storage_service_sdcard_get_mount_point();
    time_t now = time(NULL);
    if (now >= 1700000000) {
        (void)obd_logger_build_synced_filename(mp, (uint32_t)now, s_active_file, sizeof(s_active_file));
    } else {
        snprintf(s_active_file, sizeof(s_active_file), "%s/obd_unsynced.csv", mp);
    }
    if (storage_service_sdcard_lock(1000)) {
        FILE *f = fopen(s_active_file, "a");
        if (f != NULL) {
            fputs("timestamp,pid,desc,value,unit\n", f);
            fclose(f);
        }
        storage_service_sdcard_unlock();
    }
}

static void logger_task(void *arg)
{
    (void)arg;
    log_msg_t msg;
    while (!s_stop_req) {
        if (xQueueReceive(s_queue, &msg, pdMS_TO_TICKS(250)) != pdTRUE) {
            continue;
        }
        if (msg.type == LOG_MSG_ROW) {
            if (obd_reader_is_sim_mode()) continue;
            ensure_active_file();
            if (s_active_file[0] != '\0' && storage_service_sdcard_lock(1000)) {
                FILE *f = fopen(s_active_file, "a");
                if (f != NULL) {
                    fputs(msg.row, f);
                    fclose(f);
                }
                storage_service_sdcard_unlock();
            }
            obd_sd_action_t act = obd_logger_eval_storage_action(storage_service_sdcard_get_free_bytes());
            if (act != OBD_SD_ACTION_NONE) {
                cleanup_sd_files(act);
                if (act == OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD) {
                    upload_pending_logs();
                }
            }
        } else if (msg.type == LOG_MSG_TIME_SYNCED) {
            time_t now = time(NULL);
            if (s_active_file[0] != '\0' && strstr(s_active_file, "unsynced") != NULL && now >= 1700000000) {
                char new_path[128];
                if (obd_logger_build_synced_filename(storage_service_sdcard_get_mount_point(),
                                                     (uint32_t)now, new_path, sizeof(new_path))) {
                    if (storage_service_sdcard_lock(1000)) {
                        if (rename(s_active_file, new_path) == 0) {
                            snprintf(s_active_file, sizeof(s_active_file), "%s", new_path);
                        }
                        storage_service_sdcard_unlock();
                    }
                }
            }
        } else if (msg.type == LOG_MSG_UPLOAD) {
            upload_pending_logs();
        }
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

bool obd_logger_start(const char *google_drive_url)
{
    if (s_running) return true;
    snprintf(s_drive_url, sizeof(s_drive_url), "%s", google_drive_url != NULL ? google_drive_url : "");
    s_active_file[0] = '\0';
    s_stop_req = false;
    s_queue = xQueueCreate(16, sizeof(log_msg_t));
    if (s_queue == NULL) return false;
    wifi_service_register_time_sync_cb(obd_logger_on_time_synced);
    if (xTaskCreate(logger_task, "obd_logger", 6144, NULL, 3, &s_task) != pdPASS) {
        wifi_service_unregister_time_sync_cb(obd_logger_on_time_synced);
        vQueueDelete(s_queue);
        s_queue = NULL;
        return false;
    }
    s_running = true;
    return true;
}

void obd_logger_stop(void)
{
    if (!s_running) return;
    wifi_service_unregister_time_sync_cb(obd_logger_on_time_synced);
    s_stop_req = true;
    int wait_ms = 0;
    while (s_task != NULL && wait_ms < 2500) {
        vTaskDelay(pdMS_TO_TICKS(25));
        wait_ms += 25;
    }
    if (s_queue != NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }
    s_active_file[0] = '\0';
    s_running = false;
}

void obd_logger_write_row(const char *pid, const char *desc, float value, const char *unit)
{
    if (!s_running || s_queue == NULL || obd_reader_is_sim_mode()) return;
    log_msg_t msg = { .type = LOG_MSG_ROW };
    (void)obd_logger_format_csv_row((uint32_t)time(NULL), pid, desc, value, unit, msg.row, sizeof(msg.row));
    (void)xQueueSend(s_queue, &msg, 0);
}

void obd_logger_on_time_synced(void)
{
    if (!s_running || s_queue == NULL) return;
    log_msg_t msg = { .type = LOG_MSG_TIME_SYNCED };
    (void)xQueueSend(s_queue, &msg, 0);
}

bool obd_logger_trigger_upload(void)
{
    if (!s_running || s_queue == NULL || ota_service_is_busy()) return false;
    log_msg_t msg = { .type = LOG_MSG_UPLOAD };
    return (xQueueSend(s_queue, &msg, 0) == pdTRUE);
}

bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz)
{
    if (ota_service_is_busy()) {
        if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "OTA ativo");
        return false;
    }
    if (!is_valid_drive_url()) {
        if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "URL nao configurada");
        return false;
    }
    bool ok = false;
    ble_service_pause_scan_for_wifi();
    if (wifi_service_acquire()) {
        if (wifi_service_connect_known_networks(8000)) {
            esp_http_client_config_t cfg = {
                .url = s_drive_url,
                .method = HTTP_METHOD_GET,
                .crt_bundle_attach = esp_crt_bundle_attach,
                .timeout_ms = 12000,
            };
            esp_http_client_handle_t cli = esp_http_client_init(&cfg);
            if (cli != NULL) {
                if (esp_http_client_perform(cli) == ESP_OK) {
                    int code = esp_http_client_get_status_code(cli);
                    ok = (code >= 200 && code < 400);
                    if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "HTTP %d", code);
                }
                esp_http_client_cleanup(cli);
            }
            wifi_service_disconnect();
        }
        wifi_service_release();
    }
    ble_service_resume_scan_after_wifi();
    if (!ok && out_msg != NULL && msg_sz > 0 && out_msg[0] == '\0') {
        snprintf(out_msg, msg_sz, "Falha conexao");
    }
    return ok;
}

int obd_logger_list_sd_files(char *out_buf, size_t buf_sz)
{
    if (!storage_service_sdcard_is_mounted()) {
        if (out_buf != NULL && buf_sz > 0) snprintf(out_buf, buf_sz, "SD nao montado");
        return 0;
    }
    int count = 0;
    size_t pos = 0;
    if (out_buf != NULL && buf_sz > 0) out_buf[0] = '\0';
    if (!storage_service_sdcard_lock(1000)) return 0;
    DIR *dir = opendir(storage_service_sdcard_get_mount_point());
    if (dir != NULL) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strstr(ent->d_name, ".csv") != NULL) {
                count++;
                if (out_buf != NULL && pos + 2 < buf_sz) {
                    int n = snprintf(out_buf + pos, buf_sz - pos, "%s\n", ent->d_name);
                    if (n > 0) pos += (size_t)n;
                }
            }
        }
        closedir(dir);
    }
    storage_service_sdcard_unlock();
    return count;
}

#else
bool obd_logger_start(const char *google_drive_url)
{
    snprintf(s_drive_url, sizeof(s_drive_url), "%s", google_drive_url != NULL ? google_drive_url : "");
    s_running = true;
    return true;
}
void obd_logger_stop(void) { s_running = false; }
void obd_logger_write_row(const char *pid, const char *desc, float value, const char *unit)
{
    (void)pid; (void)desc; (void)value; (void)unit;
}
void obd_logger_on_time_synced(void) {}
bool obd_logger_trigger_upload(void) { return s_running; }
bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz)
{
    if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "Sim: HTTP 200 OK");
    return true;
}
int obd_logger_list_sd_files(char *out_buf, size_t buf_sz)
{
    if (out_buf != NULL && buf_sz > 0) snprintf(out_buf, buf_sz, "obd_mock.csv\n");
    return 1;
}
#endif

bool obd_logger_is_running(void) { return s_running; }
