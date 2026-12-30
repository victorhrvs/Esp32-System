#include "storage_service.h"
#include "system_config_storage.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static storage_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

static bool validate_and_mktime(int y, int m, int d, int hr, int min, int sec, uint32_t *out_epoch)
{
    if (y < 2026 || m < 1 || m > 12 || d < 1 || d > 31 ||
        hr < 0 || hr > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) {
        return false;
    }
    struct tm tm_file;
    memset(&tm_file, 0, sizeof(tm_file));
    tm_file.tm_year = y - 1900;
    tm_file.tm_mon = m - 1;
    tm_file.tm_mday = d;
    tm_file.tm_hour = hr;
    tm_file.tm_min = min;
    tm_file.tm_sec = sec;
    tm_file.tm_isdst = -1;
    time_t t = mktime(&tm_file);
    if (t == (time_t)-1 || (uint64_t)t < (uint64_t)STORAGE_SERVICE_MIN_VALID_EPOCH) {
        return false;
    }
    if (out_epoch != NULL) {
        *out_epoch = (uint32_t)t;
    }
    return true;
}

bool storage_service_parse_log_filename_epoch(const char *filename, uint32_t *out_epoch)
{
    if (filename == NULL || filename[0] == '\0') {
        return false;
    }
    const char *base = strrchr(filename, '/');
    base = (base != NULL) ? (base + 1) : filename;

    int y = 0, m = 0, d = 0, hr = 0, min = 0, sec = 0;
    if (sscanf(base, "%4d-%2d-%2d %2d-%2d-%2d", &y, &m, &d, &hr, &min, &sec) == 6) {
        return validate_and_mktime(y, m, d, hr, min, sec, out_epoch);
    }
    if (sscanf(base, "obd_%4d%2d%2d_%2d%2d%2d", &y, &m, &d, &hr, &min, &sec) == 6) {
        return validate_and_mktime(y, m, d, hr, min, sec, out_epoch);
    }
    return false;
}

uint32_t storage_service_select_restore_epoch(uint32_t sd_latest_epoch, uint32_t nvs_saved_epoch)
{
    uint32_t sd_cand = (sd_latest_epoch >= STORAGE_SERVICE_MIN_VALID_EPOCH)
                           ? (sd_latest_epoch + 1U)
                           : 0U;
    uint32_t nvs_cand = (nvs_saved_epoch >= STORAGE_SERVICE_MIN_VALID_EPOCH)
                            ? nvs_saved_epoch
                            : 0U;
    return (sd_cand >= nvs_cand) ? sd_cand : nvs_cand;
}

void storage_service_set_ops(const storage_service_ops_t *ops)
{
    if (ops != NULL) {
        s_custom_ops = *ops;
        s_has_custom_ops = true;
    } else {
        memset(&s_custom_ops, 0, sizeof(s_custom_ops));
        s_has_custom_ops = false;
    }
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include <dirent.h>
#include <sys/time.h>
#include "esp_log.h"
#include "bsp_sdcard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "storage_service";
static SemaphoreHandle_t s_sd_mutex = NULL;

static void ensure_sd_mutex(void)
{
    if (s_sd_mutex == NULL) {
        s_sd_mutex = xSemaphoreCreateRecursiveMutex();
    }
}

bool storage_service_sdcard_lock(uint32_t timeout_ms)
{
    ensure_sd_mutex();
    if (s_sd_mutex == NULL) {
        return false;
    }
    TickType_t ticks = (timeout_ms == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return (xSemaphoreTakeRecursive(s_sd_mutex, ticks) == pdTRUE);
}

void storage_service_sdcard_unlock(void)
{
    if (s_sd_mutex != NULL) {
        (void)xSemaphoreGiveRecursive(s_sd_mutex);
    }
}

bool storage_service_sdcard_init(void)
{
    ensure_sd_mutex();
    return (bsp_sdcard_init() == ESP_OK);
}

bool storage_service_sdcard_format(void)
{
    bool locked = storage_service_sdcard_lock(5000);
    bool ok = (bsp_sdcard_format() == ESP_OK);
    if (locked) {
        storage_service_sdcard_unlock();
    }
    return ok;
}

bool storage_service_sdcard_is_mounted(void)
{
    if (s_has_custom_ops && s_custom_ops.is_mounted != NULL) {
        return s_custom_ops.is_mounted();
    }
    return bsp_sdcard_is_mounted();
}

uint64_t storage_service_sdcard_get_size(void)
{
    if (s_has_custom_ops && s_custom_ops.get_size != NULL) {
        return s_custom_ops.get_size();
    }
    return bsp_sdcard_get_size();
}

uint64_t storage_service_sdcard_get_free_bytes(void)
{
    if (s_has_custom_ops && s_custom_ops.get_free_bytes != NULL) {
        return s_custom_ops.get_free_bytes();
    }
    return bsp_sdcard_get_free_bytes();
}

const char *storage_service_sdcard_get_mount_point(void)
{
    if (s_has_custom_ops && s_custom_ops.get_mount_point != NULL) {
        return s_custom_ops.get_mount_point();
    }
    return bsp_sdcard_get_mount_point();
}

bool storage_service_restore_offline_clock(void)
{
    time_t now = time(NULL);
    struct tm tm_now;
    if (localtime_r(&now, &tm_now) != NULL && (tm_now.tm_year + 1900) >= 2026) {
        return false;
    }

    uint32_t sd_latest = 0U;
    if (storage_service_sdcard_is_mounted() && storage_service_sdcard_lock(1000)) {
        const char *mp = storage_service_sdcard_get_mount_point();
        DIR *dir = (mp != NULL) ? opendir(mp) : NULL;
        if (dir != NULL) {
            struct dirent *ent;
            while ((ent = readdir(dir)) != NULL) {
                uint32_t ep = 0U;
                if (storage_service_parse_log_filename_epoch(ent->d_name, &ep) && ep > sd_latest) {
                    sd_latest = ep;
                }
            }
            closedir(dir);
        }
        storage_service_sdcard_unlock();
    }

    uint32_t nvs_saved = system_config_load_last_epoch(0U);
    uint32_t target = storage_service_select_restore_epoch(sd_latest, nvs_saved);
    if (target < STORAGE_SERVICE_MIN_VALID_EPOCH) {
        return false;
    }

    struct timeval tv = {
        .tv_sec = (time_t)target,
        .tv_usec = 0,
    };
    if (settimeofday(&tv, NULL) != 0) {
        return false;
    }
    time_t t_new = (time_t)target;
    struct tm tm_new;
    if (localtime_r(&t_new, &tm_new) != NULL) {
        char buf[32];
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_new);
        ESP_LOGI(TAG, "Offline clock restored to %s (sd=%lu, nvs=%lu)",
                 buf, (unsigned long)sd_latest, (unsigned long)nvs_saved);
    }
    return true;
}
#else
bool storage_service_sdcard_lock(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return true;
}
void storage_service_sdcard_unlock(void) {}
bool storage_service_sdcard_init(void) { return true; }
bool storage_service_sdcard_format(void) { return true; }
bool storage_service_sdcard_is_mounted(void)
{
    if (s_has_custom_ops && s_custom_ops.is_mounted != NULL) {
        return s_custom_ops.is_mounted();
    }
    return true;
}
uint64_t storage_service_sdcard_get_size(void)
{
    if (s_has_custom_ops && s_custom_ops.get_size != NULL) {
        return s_custom_ops.get_size();
    }
    return 32ULL * 1024ULL * 1024ULL * 1024ULL;
}
uint64_t storage_service_sdcard_get_free_bytes(void)
{
    if (s_has_custom_ops && s_custom_ops.get_free_bytes != NULL) {
        return s_custom_ops.get_free_bytes();
    }
    return 24ULL * 1024ULL * 1024ULL * 1024ULL;
}
const char *storage_service_sdcard_get_mount_point(void)
{
    if (s_has_custom_ops && s_custom_ops.get_mount_point != NULL) {
        return s_custom_ops.get_mount_point();
    }
    return "/sdcard";
}
bool storage_service_restore_offline_clock(void) { return false; }
#endif
