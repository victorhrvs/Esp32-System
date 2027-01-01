#include "obd_logger.h"
#include "obd_reader.h"
#include "storage_service.h"
#include "phone_sync.h"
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
#include "esp_timer.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#if defined(CONFIG_ESP_TASK_WDT_EN)
#include "esp_task_wdt.h"
#endif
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

obd_sd_cleanup_action_t obd_logger_decide_sd_cleanup(uint64_t free_mb, bool has_uploaded, bool has_pending)
{
    if (free_mb > OBD_LOG_CLEANUP_LOW_MB) {
        return OBD_SD_CLEANUP_NONE;
    }
    if (has_uploaded) {
        return OBD_SD_CLEANUP_DELETE_UPLOADED;
    }
    if (!has_pending) {
        return OBD_SD_CLEANUP_NONE;
    }
    if (free_mb < OBD_LOG_CLEANUP_CRITICAL_MB) {
        return OBD_SD_CLEANUP_DELETE_PENDING_CRITICAL;
    }
    return OBD_SD_CLEANUP_TRIGGER_UPLOAD;
}

size_t obd_logger_format_csv_row(double seconds, const char *pid, const char *desc,
                                 float value, const char *unit,
                                 const char *lat, const char *lon,
                                 char *out_buf, size_t out_sz)
{
    if (out_buf == NULL || out_sz == 0) {
        return 0;
    }
    int n = snprintf(out_buf, out_sz, "%.6f,%s,%s,%.2f,%s,%s,%s\n",
                     seconds,
                     pid != NULL ? pid : "",
                     desc != NULL ? desc : "",
                     value,
                     unit != NULL ? unit : "",
                     lat != NULL ? lat : "",
                     lon != NULL ? lon : "");
    if (n < 0) {
        out_buf[0] = '\0';
        return 0;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1) : (size_t)n;
}

bool obd_logger_build_synced_filename(const char *mount_point, uint32_t epoch_sec,
                                      bool car_off, char *out_path, size_t out_sz)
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
    int n = snprintf(out_path, out_sz, "%s/%04d-%02d-%02d %02d-%02d-%02d%s",
                     mount_point,
                     tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                     tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec,
                     car_off ? " Desligado.csv" : ".csv");
    return (n > 0 && (size_t)n < out_sz);
}

bool obd_logger_build_renamed_path(const char *old_path, const char *mount_point,
                                   const char *new_time_str, char *out, size_t out_size)
{
    if (old_path == NULL || mount_point == NULL || new_time_str == NULL || out == NULL || out_size == 0) {
        return false;
    }
    const char *off_suffix = " Desligado.csv";
    size_t old_len = strlen(old_path);
    size_t off_len = strlen(off_suffix);
    bool is_off_file = (old_len >= off_len && strcmp(old_path + old_len - off_len, off_suffix) == 0);
    const char *suffix = is_off_file ? off_suffix : ".csv";

    int n = snprintf(out, out_size, "%s/%s%s", mount_point, new_time_str, suffix);
    return (n > 0 && (size_t)n < out_size);
}

size_t obd_logger_url_encode_filename(const char *filename, char *out, size_t out_sz)
{
    if (out == NULL || out_sz == 0) {
        return 0;
    }
    if (filename == NULL) {
        out[0] = '\0';
        return 0;
    }
    size_t j = 0;
    for (size_t i = 0; filename[i] != '\0'; i++) {
        if (filename[i] == ' ') {
            if (j + 3 >= out_sz) break;
            out[j++] = '%';
            out[j++] = '2';
            out[j++] = '0';
        } else {
            if (j + 1 >= out_sz) break;
            out[j++] = filename[i];
        }
    }
    out[j] = '\0';
    return j;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

typedef enum {
    LOG_MSG_ROW = 0,
    LOG_MSG_CLEAR_ACTIVE,
    LOG_MSG_TIME_SYNCED,
    LOG_MSG_UPLOAD,
} log_msg_type_t;

typedef struct {
    uint8_t type;
    char row[160];
} log_msg_t;

typedef struct {
    obd_async_status_cb_t cb;
    void *user_data;
    char drive_url[256];
} async_op_param_t;

static SemaphoreHandle_t s_mux = NULL;
static QueueHandle_t s_queue = NULL;
static TaskHandle_t s_task = NULL;
static volatile bool s_stop_req = false;
static volatile bool s_uploading = false;
static volatile bool s_testing_script = false;
static char s_active_file[128] = "";

static char s_batch_buf[OBD_LOG_BATCH_BUF_SIZE];
static size_t s_batch_len = 0;
static TickType_t s_batch_first_tick = 0;
static uint32_t s_dropped_rows = 0;

static void lock_logger(void)
{
    if (s_mux == NULL) s_mux = xSemaphoreCreateMutex();
    if (s_mux != NULL) xSemaphoreTake(s_mux, portMAX_DELAY);
}

static void unlock_logger(void)
{
    if (s_mux != NULL) xSemaphoreGive(s_mux);
}

static bool is_valid_drive_url_str(const char *url)
{
    return (url != NULL && url[0] != '\0' &&
            strstr(url, "YOUR_SCRIPT_ID") == NULL &&
            strstr(url, "SUA_MACRO_AQUI") == NULL);
}

static bool has_suffix(const char *name, const char *suffix)
{
    size_t nl = strlen(name);
    size_t sl = strlen(suffix);
    return (nl >= sl && strcmp(name + (nl - sl), suffix) == 0);
}

static esp_err_t http_write_all(esp_http_client_handle_t client, const char *buf, size_t len)
{
    size_t offset = 0;
    while (offset < len) {
        int written = esp_http_client_write(client, buf + offset, (int)(len - offset));
        if (written <= 0) {
            return ESP_FAIL;
        }
        offset += (size_t)written;
    }
    return ESP_OK;
}

static esp_err_t perform_http_post_bytes(const char *base_url, const char *fname,
                                         const char *data, size_t len, int *out_status)
{
    if (out_status != NULL) *out_status = 0;
    if (!is_valid_drive_url_str(base_url)) {
        return ESP_FAIL;
    }
    char enc_name[128];
    (void)obd_logger_url_encode_filename(fname, enc_name, sizeof(enc_name));
    char url[544];
    int url_len = snprintf(url, sizeof(url), "%s?filename=%s", base_url, enc_name);
    if (url_len <= 0 || (size_t)url_len >= sizeof(url)) {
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
        return ESP_FAIL;
    }
    esp_http_client_set_header(cli, "Content-Type", "text/csv");
    esp_err_t err = esp_http_client_open(cli, (int)len);
    if (err == ESP_OK) {
        err = http_write_all(cli, data, len);
    }
    int status = 0;
    if (err == ESP_OK && esp_http_client_fetch_headers(cli) >= 0) {
        status = esp_http_client_get_status_code(cli);
    } else {
        err = ESP_FAIL;
    }
    if (out_status != NULL) *out_status = status;
    esp_http_client_cleanup(cli);
    return (err == ESP_OK && (status == 200 || status == 201 || status == 302)) ? ESP_OK : ESP_FAIL;
}

static esp_err_t perform_http_post_stream(const char *base_url, const char *fname, FILE *f, size_t file_size)
{
    if (!is_valid_drive_url_str(base_url)) {
        return ESP_FAIL;
    }
    char enc_name[128];
    (void)obd_logger_url_encode_filename(fname, enc_name, sizeof(enc_name));
    char url[544];
    int url_len = snprintf(url, sizeof(url), "%s?filename=%s", base_url, enc_name);
    if (url_len <= 0 || (size_t)url_len >= sizeof(url)) {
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
        return ESP_FAIL;
    }
    esp_http_client_set_header(cli, "Content-Type", "text/csv");

    esp_err_t err = esp_http_client_open(cli, (int)file_size);
    if (err != ESP_OK) {
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }

    char *chunk = (char *)malloc(2048);
    if (chunk == NULL) {
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }

    if (storage_service_sdcard_lock(2000)) {
        fseek(f, 0, SEEK_SET);
        storage_service_sdcard_unlock();
    }

    while (1) {
        size_t read_bytes = 0;
        if (!storage_service_sdcard_lock(3000)) {
            err = ESP_FAIL;
            break;
        }
        read_bytes = fread(chunk, 1, 2048, f);
        storage_service_sdcard_unlock();

        if (read_bytes == 0) {
            break;
        }
        if (http_write_all(cli, chunk, read_bytes) != ESP_OK) {
            err = ESP_FAIL;
            break;
        }
    }
    free(chunk);

    int status = 0;
    if (err == ESP_OK && esp_http_client_fetch_headers(cli) >= 0) {
        status = esp_http_client_get_status_code(cli);
    } else {
        err = ESP_FAIL;
    }
    esp_http_client_cleanup(cli);
    return (err == ESP_OK && (status == 200 || status == 201 || status == 302)) ? ESP_OK : ESP_FAIL;
}

static int upload_pending_logs_with_url(const char *base_url)
{
    if (!storage_service_sdcard_is_mounted()) {
        return -1;
    }
    if (!is_valid_drive_url_str(base_url)) {
        return -2;
    }

    char active_copy[128] = "";
    lock_logger();
    snprintf(active_copy, sizeof(active_copy), "%s", s_active_file);
    unlock_logger();

    const char *mp = storage_service_sdcard_get_mount_point();
    if (!storage_service_sdcard_lock(2000)) {
        return -1;
    }
    DIR *dir = opendir(mp);
    storage_service_sdcard_unlock();
    if (dir == NULL) {
        return -1;
    }

    #define OBD_UPLOAD_MAX_CONSECUTIVE_FAILS 3
    int uploaded = 0;
    int consecutive_failures = 0;
    struct dirent *ent;
    while (!ota_service_is_busy()) {
        if (!storage_service_sdcard_lock(2000)) {
            break;
        }
        ent = readdir(dir);
        storage_service_sdcard_unlock();
        if (ent == NULL) {
            break;
        }
        if (!has_suffix(ent->d_name, ".csv")) {
            continue;
        }
        char path[288];
        snprintf(path, sizeof(path), "%s/%s", mp, ent->d_name);
        if (active_copy[0] != '\0' && strcmp(path, active_copy) == 0) {
            continue;
        }

        struct stat st;
        int stat_res = -1;
        if (storage_service_sdcard_lock(2000)) {
            stat_res = stat(path, &st);
            storage_service_sdcard_unlock();
        }
        if (stat_res != 0 || st.st_size <= 0) {
            continue;
        }

        FILE *f = NULL;
        if (storage_service_sdcard_lock(2000)) {
            f = fopen(path, "rb");
            storage_service_sdcard_unlock();
        }
        if (f == NULL) {
            continue;
        }

        esp_err_t err = perform_http_post_stream(base_url, ent->d_name, f, (size_t)st.st_size);

        if (storage_service_sdcard_lock(2000)) {
            fclose(f);
            storage_service_sdcard_unlock();
        }

        if (err == ESP_OK) {
            consecutive_failures = 0;
            char done_path[304];
            snprintf(done_path, sizeof(done_path), "%s.uploaded", path);
            if (storage_service_sdcard_lock(1000)) {
                (void)rename(path, done_path);
                storage_service_sdcard_unlock();
            }
            uploaded++;
            ESP_LOGI(TAG, "Uploaded %s", ent->d_name);
        } else {
            consecutive_failures++;
            if (consecutive_failures >= OBD_UPLOAD_MAX_CONSECUTIVE_FAILS) {
                ESP_LOGW(TAG, "Aborting upload batch after %d consecutive network errors (uploaded=%d)",
                         consecutive_failures, uploaded);
                break;
            }
        }
    }

    if (storage_service_sdcard_lock(2000)) {
        closedir(dir);
        storage_service_sdcard_unlock();
    }
    return uploaded;
}

int obd_logger_upload_sd_files_count(void)
{
    char url_copy[256];
    lock_logger();
    snprintf(url_copy, sizeof(url_copy), "%s", s_drive_url);
    unlock_logger();
    return upload_pending_logs_with_url(url_copy);
}

static void notify_async(const async_op_param_t *p, const char *msg, bool done, bool ok)
{
    if (p != NULL && p->cb != NULL) {
        p->cb(msg, done, ok, p->user_data);
    }
}

static void auto_upload_task(void *arg)
{
    async_op_param_t *p = (async_op_param_t *)arg;
    bool ok = false;

    if (ota_service_is_busy()) {
        notify_async(p, "OTA ativo", true, false);
    } else if (!storage_service_sdcard_is_mounted()) {
        notify_async(p, "SD nao montado", true, false);
    } else if (!is_valid_drive_url_str(p->drive_url)) {
        notify_async(p, "URL Drive nao configurada", true, false);
    } else {
        notify_async(p, "Conectando Wi-Fi...", false, false);
        ble_service_pause_scan_for_wifi();
        if (wifi_service_acquire()) {
            if (!ota_service_is_busy() && !wifi_service_is_softap_active() &&
                wifi_service_connect_known_networks(8000)) {
                notify_async(p, "Enviando logs...", false, false);
                int count = upload_pending_logs_with_url(p->drive_url);
                wifi_service_disconnect();
                if (count > 0) {
                    char msg[64];
                    snprintf(msg, sizeof(msg), "Upload Concluido: %d arquivo(s)", count);
                    notify_async(p, msg, true, true);
                    ok = true;
                } else if (count == 0) {
                    notify_async(p, "Sem logs pendentes", true, true);
                    ok = true;
                } else {
                    notify_async(p, "Erro no upload", true, false);
                }
            } else {
                notify_async(p, "Falha: Sem Wi-Fi", true, false);
            }
            wifi_service_release();
        } else {
            notify_async(p, "Falha ao ligar Wi-Fi", true, false);
        }
        ble_service_resume_scan_after_wifi();
    }

    (void)ok;
    lock_logger();
    s_uploading = false;
    unlock_logger();
    free(p);
    vTaskDelete(NULL);
}

static bool spawn_auto_upload_task(obd_async_status_cb_t cb, void *user_data)
{
    lock_logger();
    if (s_uploading || ota_service_is_busy()) {
        unlock_logger();
        if (cb != NULL) {
            cb(ota_service_is_busy() ? "OTA ativo" : "Upload em andamento", true, false, user_data);
        }
        return false;
    }
    async_op_param_t *p = (async_op_param_t *)calloc(1, sizeof(async_op_param_t));
    if (p == NULL) {
        unlock_logger();
        return false;
    }
    p->cb = cb;
    p->user_data = user_data;
    snprintf(p->drive_url, sizeof(p->drive_url), "%s", s_drive_url);
    s_uploading = true;
    unlock_logger();

    if (xTaskCreate(auto_upload_task, "obd_upload", 8192, p, 4, NULL) != pdPASS) {
        free(p);
        lock_logger();
        s_uploading = false;
        unlock_logger();
        if (cb != NULL) {
            cb("Sem memoria p/ upload", true, false, user_data);
        }
        return false;
    }
    return true;
}

static void check_and_cleanup_space(void)
{
    if (!storage_service_sdcard_is_mounted()) {
        return;
    }
    char active_name[128] = "";
    lock_logger();
    const char *slash = strrchr(s_active_file, '/');
    const char *base = (slash != NULL) ? (slash + 1) : s_active_file;
    snprintf(active_name, sizeof(active_name), "%.*s", (int)(sizeof(active_name) - 1U), base);
    unlock_logger();

    bool upload_triggered = false;
    for (int iter = 0; iter < 64; iter++) {
        if (!storage_service_sdcard_lock(2000)) {
            break;
        }
        uint64_t free_bytes = storage_service_sdcard_get_free_bytes();
        uint64_t free_mb = free_bytes / (1024ULL * 1024ULL);
        if (free_mb > OBD_LOG_CLEANUP_LOW_MB) {
            storage_service_sdcard_unlock();
            break;
        }

        const char *mp = storage_service_sdcard_get_mount_point();
        DIR *dir = opendir(mp);
        if (dir == NULL) {
            storage_service_sdcard_unlock();
            break;
        }

        char oldest_uploaded[256] = "";
        char oldest_pending[256] = "";
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (has_suffix(ent->d_name, ".csv.uploaded")) {
                if (oldest_uploaded[0] == '\0' || strcmp(ent->d_name, oldest_uploaded) < 0) {
                    snprintf(oldest_uploaded, sizeof(oldest_uploaded), "%.*s",
                             (int)(sizeof(oldest_uploaded) - 1U), ent->d_name);
                }
            } else if (has_suffix(ent->d_name, ".csv")) {
                if (active_name[0] != '\0' && strcmp(ent->d_name, active_name) == 0) {
                    continue;
                }
                if (oldest_pending[0] == '\0' || strcmp(ent->d_name, oldest_pending) < 0) {
                    snprintf(oldest_pending, sizeof(oldest_pending), "%.*s",
                             (int)(sizeof(oldest_pending) - 1U), ent->d_name);
                }
            }
        }
        closedir(dir);

        obd_sd_cleanup_action_t act = obd_logger_decide_sd_cleanup(
            free_mb, oldest_uploaded[0] != '\0', oldest_pending[0] != '\0');
        if (act == OBD_SD_CLEANUP_NONE) {
            storage_service_sdcard_unlock();
            break;
        }

        char target[320];
        if (act == OBD_SD_CLEANUP_DELETE_UPLOADED) {
            snprintf(target, sizeof(target), "%.48s/%.255s", mp, oldest_uploaded);
            ESP_LOGW(TAG, "FIFO cleanup uploaded (%llu MB free): %s", free_mb, target);
            int res = unlink(target);
            storage_service_sdcard_unlock();
            if (res != 0) break;
            continue;
        }

        if (act == OBD_SD_CLEANUP_TRIGGER_UPLOAD) {
            storage_service_sdcard_unlock();
            ESP_LOGW(TAG, "SD low space (%llu MB): triggering async upload", free_mb);
            (void)spawn_auto_upload_task(NULL, NULL);
            break;
        }

        /* OBD_SD_CLEANUP_DELETE_PENDING_CRITICAL */
        snprintf(target, sizeof(target), "%.48s/%.255s", mp, oldest_pending);
        ESP_LOGW(TAG, "FIFO critical cleanup pending (%llu MB free): %s", free_mb, target);
        int res = unlink(target);
        storage_service_sdcard_unlock();
        if (!upload_triggered) {
            (void)spawn_auto_upload_task(NULL, NULL);
            upload_triggered = true;
        }
        if (res != 0) break;
    }
}

static void flush_sd_batch(void)
{
    if (s_batch_len == 0) {
        return;
    }
    if (!storage_service_sdcard_is_mounted()) {
        s_batch_len = 0;
        s_batch_first_tick = 0;
        return;
    }

    char active_copy[128] = "";
    lock_logger();
    snprintf(active_copy, sizeof(active_copy), "%s", s_active_file);
    unlock_logger();

    if (active_copy[0] == '\0') {
#if defined(CONFIG_ESP_TASK_WDT_EN)
        bool wdt_paused = (s_task != NULL && xTaskGetCurrentTaskHandle() == s_task);
        if (wdt_paused) (void)esp_task_wdt_delete(NULL);
#endif
        check_and_cleanup_space();
#if defined(CONFIG_ESP_TASK_WDT_EN)
        if (wdt_paused) (void)esp_task_wdt_add(NULL);
#endif

        const char *mp = storage_service_sdcard_get_mount_point();
        time_t now = time(NULL);
        struct tm tm_val;
        char time_str[32];
        if (localtime_r(&now, &tm_val) != NULL) {
            strftime(time_str, sizeof(time_str), "%Y-%m-%d %H-%M-%S", &tm_val);
        } else {
            snprintf(time_str, sizeof(time_str), "1970-01-01 00-00-00");
        }
        bool car_off = (obd_reader_get_car_state() == CAR_STATE_OFF);
        char new_file[128];
        snprintf(new_file, sizeof(new_file), "%s/%s%s", mp, time_str,
                 car_off ? " Desligado.csv" : ".csv");

        if (storage_service_sdcard_lock(1500)) {
            FILE *f_hdr = fopen(new_file, "w");
            if (f_hdr != NULL) {
                fputs(OBD_LOG_CSV_HEADER, f_hdr);
                fclose(f_hdr);
                lock_logger();
                snprintf(s_active_file, sizeof(s_active_file), "%s", new_file);
                snprintf(active_copy, sizeof(active_copy), "%s", new_file);
                unlock_logger();
                ESP_LOGI(TAG, "Created CSV log: %s", new_file);
            }
            storage_service_sdcard_unlock();
        }
    }

    if (active_copy[0] != '\0' && storage_service_sdcard_lock(1500)) {
        FILE *f = fopen(active_copy, "a");
        if (f != NULL) {
            (void)fwrite(s_batch_buf, 1, s_batch_len, f);
            (void)fflush(f);
            (void)fsync(fileno(f));
            fclose(f);
        }
        storage_service_sdcard_unlock();
    }

    s_batch_len = 0;
    s_batch_first_tick = 0;
}

static void handle_time_synced_internal(void)
{
    flush_sd_batch();
    if (!storage_service_sdcard_is_mounted()) {
        return;
    }
    char cur_file[128] = "";
    lock_logger();
    snprintf(cur_file, sizeof(cur_file), "%s", s_active_file);
    unlock_logger();
    if (cur_file[0] == '\0') {
        return;
    }

    time_t now = time(NULL);
    if (now < (time_t)1700000000) {
        return;
    }
    uint32_t file_epoch = 0U;
    bool parsed = storage_service_parse_log_filename_epoch(cur_file, &file_epoch);
    if (parsed) {
        double diff = difftime(now, (time_t)file_epoch);
        double abs_diff = (diff >= 0.0) ? diff : -diff;
        if (abs_diff < 3600.0) {
            return;
        }
    }

    struct tm tm_now;
    if (localtime_r(&now, &tm_now) == NULL) {
        return;
    }
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%Y-%m-%d %H-%M-%S", &tm_now);
    const char *mp = storage_service_sdcard_get_mount_point();
    char new_path[128];
    if (!obd_logger_build_renamed_path(cur_file, mp, time_str, new_path, sizeof(new_path))) {
        return;
    }
    if (strcmp(cur_file, new_path) == 0) {
        return;
    }
    if (storage_service_sdcard_lock(1500)) {
        if (rename(cur_file, new_path) == 0) {
            lock_logger();
            if (strcmp(s_active_file, cur_file) == 0) {
                snprintf(s_active_file, sizeof(s_active_file), "%s", new_path);
            }
            unlock_logger();
            ESP_LOGI(TAG, "Renamed CSV after time sync: %s -> %s", cur_file, new_path);
        }
        storage_service_sdcard_unlock();
    }
}

static void process_row_batch(const char *row)
{
    if (row == NULL || row[0] == '\0' || !storage_service_sdcard_is_mounted()) {
        return;
    }
    size_t row_len = strlen(row);
    if (row_len >= OBD_LOG_BATCH_BUF_SIZE) {
        flush_sd_batch();
        memcpy(s_batch_buf, row, OBD_LOG_BATCH_BUF_SIZE - 1);
        s_batch_len = OBD_LOG_BATCH_BUF_SIZE - 1;
        flush_sd_batch();
        return;
    }
    if (s_batch_len + row_len > OBD_LOG_BATCH_BUF_SIZE) {
        flush_sd_batch();
    }
    if (s_batch_len == 0) {
        s_batch_first_tick = xTaskGetTickCount();
    }
    memcpy(s_batch_buf + s_batch_len, row, row_len);
    s_batch_len += row_len;
    if (s_batch_len >= (OBD_LOG_BATCH_BUF_SIZE - 128U)) {
        flush_sd_batch();
    }
}

static void logger_task(void *arg)
{
    (void)arg;
    log_msg_t msg;
#if defined(CONFIG_ESP_TASK_WDT_EN)
    (void)esp_task_wdt_add(NULL);
#endif
    while (!s_stop_req) {
#if defined(CONFIG_ESP_TASK_WDT_EN)
        (void)esp_task_wdt_reset();
#endif
        if (xQueueReceive(s_queue, &msg, pdMS_TO_TICKS(250)) == pdTRUE) {
            if (msg.type == LOG_MSG_ROW) {
                if (!obd_reader_is_sim_mode()) {
                    process_row_batch(msg.row);
                }
            } else if (msg.type == LOG_MSG_CLEAR_ACTIVE) {
                flush_sd_batch();
                lock_logger();
                s_active_file[0] = '\0';
                unlock_logger();
            } else if (msg.type == LOG_MSG_TIME_SYNCED) {
                handle_time_synced_internal();
            } else if (msg.type == LOG_MSG_UPLOAD) {
                flush_sd_batch();
                (void)spawn_auto_upload_task(NULL, NULL);
            }
        }
        if (s_batch_len > 0 &&
            (xTaskGetTickCount() - s_batch_first_tick) >= pdMS_TO_TICKS(OBD_LOG_BATCH_FLUSH_MS)) {
            flush_sd_batch();
        }
    }
    flush_sd_batch();
#if defined(CONFIG_ESP_TASK_WDT_EN)
    (void)esp_task_wdt_delete(NULL);
#endif
    s_task = NULL;
    vTaskDelete(NULL);
}

bool obd_logger_start(const char *google_drive_url)
{
    if (s_running) return true;
    lock_logger();
    snprintf(s_drive_url, sizeof(s_drive_url), "%s", google_drive_url != NULL ? google_drive_url : "");
    s_active_file[0] = '\0';
    s_batch_len = 0;
    s_batch_first_tick = 0;
    s_dropped_rows = 0;
    unlock_logger();

    s_stop_req = false;
    s_queue = xQueueCreate(20, sizeof(log_msg_t));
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
    lock_logger();
    s_active_file[0] = '\0';
    unlock_logger();
    s_running = false;
}

void obd_logger_write_row(const char *pid, const char *desc, float value, const char *unit)
{
    if (!s_running || s_queue == NULL || obd_reader_is_sim_mode()) return;
    double seconds = (double)esp_timer_get_time() / 1000000.0;
    char lat[32] = "";
    char lon[32] = "";
    (void)phone_sync_get_coords(lat, sizeof(lat), lon, sizeof(lon));
    log_msg_t msg = { .type = LOG_MSG_ROW };
    (void)obd_logger_format_csv_row(seconds, pid, desc, value, unit, lat, lon, msg.row, sizeof(msg.row));
    if (xQueueSend(s_queue, &msg, 0) != pdTRUE) {
        s_dropped_rows++;
        if (s_dropped_rows == 1U || (s_dropped_rows % 25U) == 0U) {
            ESP_LOGW(TAG, "Logger queue full; dropped=%lu", (unsigned long)s_dropped_rows);
        }
    }
}

void obd_logger_clear_active_file(void)
{
    if (s_running && s_queue != NULL) {
        log_msg_t msg = { .type = LOG_MSG_CLEAR_ACTIVE };
        if (xQueueSend(s_queue, &msg, pdMS_TO_TICKS(50)) == pdTRUE) {
            return;
        }
    }
    lock_logger();
    s_active_file[0] = '\0';
    unlock_logger();
}

void obd_logger_on_time_synced(void)
{
    if (!s_running || s_queue == NULL) return;
    log_msg_t msg = { .type = LOG_MSG_TIME_SYNCED };
    (void)xQueueSend(s_queue, &msg, 0);
}

void obd_logger_trigger_pending_uploads(void)
{
    if (!s_running) return;
    if (s_queue != NULL) {
        log_msg_t msg = { .type = LOG_MSG_UPLOAD };
        if (xQueueSend(s_queue, &msg, pdMS_TO_TICKS(50)) == pdTRUE) {
            return;
        }
    }
    (void)spawn_auto_upload_task(NULL, NULL);
}

bool obd_logger_trigger_upload(void)
{
    if (!s_running || ota_service_is_busy()) return false;
    obd_logger_trigger_pending_uploads();
    return true;
}

bool obd_logger_start_upload_async(obd_async_status_cb_t cb, void *user_data)
{
    if (!s_running) {
        if (cb != NULL) cb("Logger inativo", true, false, user_data);
        return false;
    }
    return spawn_auto_upload_task(cb, user_data);
}

static void test_apps_script_task(void *arg)
{
    async_op_param_t *p = (async_op_param_t *)arg;

    if (ota_service_is_busy()) {
        notify_async(p, "OTA ativo", true, false);
    } else if (!is_valid_drive_url_str(p->drive_url)) {
        notify_async(p, "URL Drive nao configurada", true, false);
    } else {
        notify_async(p, "Conectando Wi-Fi...", false, false);
        ble_service_pause_scan_for_wifi();
        if (wifi_service_acquire()) {
            if (!ota_service_is_busy() && !wifi_service_is_softap_active() &&
                wifi_service_connect_known_networks(8000)) {
                notify_async(p, "Enviando teste...", false, false);
                const char *csv =
                    OBD_LOG_CSV_HEADER
                    "0.000000,TEST,Log de teste manual,1.00,test,,\n";
                int status = 0;
                esp_err_t err = perform_http_post_bytes(p->drive_url, "teste_conexao.csv",
                                                        csv, strlen(csv), &status);
                wifi_service_disconnect();
                char msg[64];
                if (err == ESP_OK) {
                    snprintf(msg, sizeof(msg), "Sucesso (HTTP %d)", status);
                    notify_async(p, msg, true, true);
                } else {
                    snprintf(msg, sizeof(msg), "Falha HTTP (%d)", status);
                    notify_async(p, msg, true, false);
                }
            } else {
                notify_async(p, "Falha: Sem Wi-Fi", true, false);
            }
            wifi_service_release();
        } else {
            notify_async(p, "Falha ao ligar Wi-Fi", true, false);
        }
        ble_service_resume_scan_after_wifi();
    }

    lock_logger();
    s_testing_script = false;
    unlock_logger();
    free(p);
    vTaskDelete(NULL);
}

bool obd_logger_start_test_apps_script_async(obd_async_status_cb_t cb, void *user_data)
{
    lock_logger();
    if (s_testing_script || ota_service_is_busy()) {
        unlock_logger();
        if (cb != NULL) {
            cb(ota_service_is_busy() ? "OTA ativo" : "Teste em andamento", true, false, user_data);
        }
        return false;
    }
    async_op_param_t *p = (async_op_param_t *)calloc(1, sizeof(async_op_param_t));
    if (p == NULL) {
        unlock_logger();
        return false;
    }
    p->cb = cb;
    p->user_data = user_data;
    snprintf(p->drive_url, sizeof(p->drive_url), "%s", s_drive_url);
    s_testing_script = true;
    unlock_logger();

    if (xTaskCreate(test_apps_script_task, "obd_test_drv", 8192, p, 4, NULL) != pdPASS) {
        free(p);
        lock_logger();
        s_testing_script = false;
        unlock_logger();
        if (cb != NULL) cb("Sem memoria p/ teste", true, false, user_data);
        return false;
    }
    return true;
}

bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz)
{
    if (ota_service_is_busy()) {
        if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "OTA ativo");
        return false;
    }
    if (!is_valid_drive_url_str(s_drive_url)) {
        if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "URL nao configurada");
        return false;
    }
    bool ok = false;
    int status = 0;
    ble_service_pause_scan_for_wifi();
    if (wifi_service_acquire()) {
        if (wifi_service_connect_known_networks(8000)) {
            const char *csv =
                OBD_LOG_CSV_HEADER
                "0.000000,TEST,Log de teste manual,1.00,test,,\n";
            ok = (perform_http_post_bytes(s_drive_url, "teste_conexao.csv",
                                          csv, strlen(csv), &status) == ESP_OK);
            wifi_service_disconnect();
        }
        wifi_service_release();
    }
    ble_service_resume_scan_after_wifi();
    if (out_msg != NULL && msg_sz > 0) {
        snprintf(out_msg, msg_sz, ok ? "Sucesso (HTTP %d)" : "Falha HTTP (%d)", status);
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

int obd_logger_get_stack_hwm_bytes(void)
{
    if (s_task == NULL) {
        return -1;
    }
    return (int)(uxTaskGetStackHighWaterMark(s_task) * sizeof(StackType_t));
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
void obd_logger_clear_active_file(void) {}
void obd_logger_on_time_synced(void) {}
void obd_logger_trigger_pending_uploads(void) {}
bool obd_logger_trigger_upload(void) { return s_running; }
bool obd_logger_start_upload_async(obd_async_status_cb_t cb, void *user_data)
{
    if (cb != NULL) cb("Upload Concluido: 2 arquivo(s)", true, true, user_data);
    return s_running;
}
bool obd_logger_start_test_apps_script_async(obd_async_status_cb_t cb, void *user_data)
{
    if (cb != NULL) cb("Sim: Sucesso (HTTP 200)", true, true, user_data);
    return true;
}
bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz)
{
    if (out_msg != NULL && msg_sz > 0) snprintf(out_msg, msg_sz, "Sim: Sucesso (HTTP 200)");
    return true;
}
int obd_logger_list_sd_files(char *out_buf, size_t buf_sz)
{
    if (out_buf != NULL && buf_sz > 0) snprintf(out_buf, buf_sz, "2026-12-28 08-00-01.csv\n");
    return 1;
}
int obd_logger_upload_sd_files_count(void) { return 0; }
int obd_logger_get_stack_hwm_bytes(void) { return -1; }
#endif

bool obd_logger_is_running(void) { return s_running; }
