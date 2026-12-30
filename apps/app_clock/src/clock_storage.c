#include "clock_storage.h"

#include <string.h>
#include <time.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include <sys/time.h>
#include "nvs.h"
#include "esp_log.h"
#include "system_config_storage.h"

static const char *TAG = "clock_storage";

#define CLOCK_NVS_NS        "app_clock"
#define CLOCK_NVS_KEY_PREFS "prefs"

bool clock_storage_load_prefs(clock_prefs_t *out_prefs)
{
    if (out_prefs == NULL) {
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(CLOCK_NVS_NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        clock_prefs_init_defaults(out_prefs);
        return false;
    }
    clock_prefs_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    size_t sz = sizeof(tmp);
    err = nvs_get_blob(handle, CLOCK_NVS_KEY_PREFS, &tmp, &sz);
    nvs_close(handle);

    if (err != ESP_OK || sz != sizeof(tmp)) {
        clock_prefs_init_defaults(out_prefs);
        return false;
    }
    clock_prefs_sanitize(&tmp);
    *out_prefs = tmp;
    return true;
}

bool clock_storage_save_prefs(const clock_prefs_t *prefs)
{
    if (prefs == NULL) {
        return false;
    }
    clock_prefs_t clean = *prefs;
    clean.version = CLOCK_PREFS_VERSION;
    clock_prefs_sanitize(&clean);

    nvs_handle_t handle;
    esp_err_t err = nvs_open(CLOCK_NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, CLOCK_NVS_KEY_PREFS, &clean, sizeof(clean));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs save prefs failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

void clock_storage_reset_for_test(void)
{
    nvs_handle_t handle;
    if (nvs_open(CLOCK_NVS_NS, NVS_READWRITE, &handle) == ESP_OK) {
        (void)nvs_erase_all(handle);
        (void)nvs_commit(handle);
        nvs_close(handle);
    }
}

bool clock_time_get_local(struct tm *out_tm, bool *out_valid)
{
    time_t now = time(NULL);
    bool valid = ((int64_t)now >= CLOCK_MIN_VALID_EPOCH);
    if (out_valid != NULL) {
        *out_valid = valid;
    }
    if (out_tm == NULL) {
        return valid;
    }
    struct tm local_tm;
    memset(&local_tm, 0, sizeof(local_tm));
    if (localtime_r(&now, &local_tm) == NULL) {
        memset(out_tm, 0, sizeof(*out_tm));
        return false;
    }
    *out_tm = local_tm;
    return valid;
}

bool clock_time_adjust_hm(int delta_hours, int delta_minutes)
{
    time_t now = time(NULL);
    int64_t next = clock_adjust_epoch_hm((int64_t)now, delta_hours, delta_minutes);
    struct timeval tv = {
        .tv_sec = (time_t)next,
        .tv_usec = 0,
    };
    if (settimeofday(&tv, NULL) != 0) {
        return false;
    }
    (void)system_config_save_last_epoch((uint32_t)next);
    ESP_LOGI(TAG, "Manual clock adjust (%+dh %+dm) -> epoch=%lld",
             delta_hours, delta_minutes, (long long)next);
    return true;
}

#else

static clock_prefs_t s_mock_prefs;
static bool s_mock_prefs_inited = false;
static int64_t s_sim_time_offset_sec = 0;

bool clock_storage_load_prefs(clock_prefs_t *out_prefs)
{
    if (out_prefs == NULL) {
        return false;
    }
    if (!s_mock_prefs_inited) {
        clock_prefs_init_defaults(&s_mock_prefs);
        s_mock_prefs_inited = true;
        *out_prefs = s_mock_prefs;
        return false;
    }
    clock_prefs_sanitize(&s_mock_prefs);
    *out_prefs = s_mock_prefs;
    return true;
}

bool clock_storage_save_prefs(const clock_prefs_t *prefs)
{
    if (prefs == NULL) {
        return false;
    }
    s_mock_prefs = *prefs;
    s_mock_prefs.version = CLOCK_PREFS_VERSION;
    clock_prefs_sanitize(&s_mock_prefs);
    s_mock_prefs_inited = true;
    return true;
}

void clock_storage_reset_for_test(void)
{
    clock_prefs_init_defaults(&s_mock_prefs);
    s_mock_prefs_inited = false;
    s_sim_time_offset_sec = 0;
}

bool clock_time_get_local(struct tm *out_tm, bool *out_valid)
{
    time_t now = (time_t)((int64_t)time(NULL) + s_sim_time_offset_sec);
    bool valid = ((int64_t)now >= CLOCK_MIN_VALID_EPOCH);
    if (out_valid != NULL) {
        *out_valid = valid;
    }
    if (out_tm == NULL) {
        return valid;
    }
#if defined(_WIN32)
    struct tm *lt = localtime(&now);
    if (lt == NULL) {
        memset(out_tm, 0, sizeof(*out_tm));
        return false;
    }
    *out_tm = *lt;
#else
    struct tm local_tm;
    memset(&local_tm, 0, sizeof(local_tm));
    if (localtime_r(&now, &local_tm) == NULL) {
        memset(out_tm, 0, sizeof(*out_tm));
        return false;
    }
    *out_tm = local_tm;
#endif
    return valid;
}

bool clock_time_adjust_hm(int delta_hours, int delta_minutes)
{
    int64_t raw_now = (int64_t)time(NULL);
    int64_t cur = raw_now + s_sim_time_offset_sec;
    int64_t next = clock_adjust_epoch_hm(cur, delta_hours, delta_minutes);
    s_sim_time_offset_sec = next - raw_now;
    return true;
}

#endif
