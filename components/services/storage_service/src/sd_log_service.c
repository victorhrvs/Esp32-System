#include "sd_log_service.h"
#include "storage_service.h"
#include "system_config_storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static bool is_boot_filename(const char *name)
{
    return (name != NULL &&
            (strncmp(name, "sys_boot_", 9) == 0 ||
             strncmp(name, "power_boot_", 11) == 0));
}

static bool is_file_older(const char *a, const char *b)
{
    bool ba = is_boot_filename(a);
    bool bb = is_boot_filename(b);
    if (ba != bb) {
        return ba;
    }
    return (strcmp(a, b) < 0);
}

bool sd_log_is_safe_filename(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    size_t len = strlen(name);
    if (len <= 4U || len >= SD_LOG_FILENAME_MAX) {
        return false;
    }
    const char *ext = name + (len - 4U);
    if (strcmp(ext, ".log") != 0 && strcmp(ext, ".csv") != 0) {
        return false;
    }
    if (strstr(name, "..") != NULL) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c == '/' || c == '\\' || c < 0x20U || c > 0x7EU) {
            return false;
        }
    }
    return true;
}

static bool format_prefixed_filename(const char *prefix,
                                     const char *ext,
                                     uint32_t epoch_sec,
                                     uint32_t boot_seq,
                                     uint16_t part_idx,
                                     char *out,
                                     size_t out_sz)
{
    if (out == NULL || out_sz == 0U || prefix == NULL || ext == NULL) {
        return false;
    }
    out[0] = '\0';

    int n = -1;
    if (epoch_sec >= STORAGE_SERVICE_MIN_VALID_EPOCH) {
        time_t t = (time_t)epoch_sec;
        struct tm tm_val;
        memset(&tm_val, 0, sizeof(tm_val));
#if defined(_WIN32)
        if (localtime_s(&tm_val, &t) != 0) {
            return false;
        }
#else
        if (localtime_r(&t, &tm_val) == NULL) {
            return false;
        }
#endif
        if (part_idx > 1U) {
            n = snprintf(out, out_sz, "%s_%04d%02d%02d_%02d%02d%02d_p%02u%s",
                         prefix,
                         tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                         tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec,
                         (unsigned)part_idx, ext);
        } else {
            n = snprintf(out, out_sz, "%s_%04d%02d%02d_%02d%02d%02d%s",
                         prefix,
                         tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                         tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec, ext);
        }
    } else {
        uint32_t seq = (boot_seq == 0U) ? 1U : boot_seq;
        if (part_idx > 1U) {
            n = snprintf(out, out_sz, "%s_boot_%04lu_p%02u%s",
                         prefix, (unsigned long)seq, (unsigned)part_idx, ext);
        } else {
            n = snprintf(out, out_sz, "%s_boot_%04lu%s",
                         prefix, (unsigned long)seq, ext);
        }
    }
    return (n > 0 && (size_t)n < out_sz);
}

bool sd_log_format_filename(uint32_t epoch_sec,
                            uint32_t boot_seq,
                            uint16_t part_idx,
                            char *out,
                            size_t out_sz)
{
    return format_prefixed_filename("sys", ".log", epoch_sec, boot_seq, part_idx, out, out_sz);
}

bool sd_log_format_power_filename(uint32_t epoch_sec,
                                  uint32_t boot_seq,
                                  uint16_t part_idx,
                                  char *out,
                                  size_t out_sz)
{
    return format_prefixed_filename("power", ".csv", epoch_sec, boot_seq, part_idx, out, out_sz);
}

size_t sd_log_format_line_prefix(uint32_t epoch_sec,
                                 bool clock_valid,
                                 char *out,
                                 size_t out_sz)
{
    if (out == NULL || out_sz == 0U) {
        return 0U;
    }
    out[0] = '\0';

    int n = 0;
    if (clock_valid && epoch_sec >= STORAGE_SERVICE_MIN_VALID_EPOCH) {
        time_t t = (time_t)epoch_sec;
        struct tm tm_val;
        memset(&tm_val, 0, sizeof(tm_val));
#if defined(_WIN32)
        if (localtime_s(&tm_val, &t) == 0) {
            n = snprintf(out, out_sz, "[%02d:%02d:%02d] ",
                         tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
        } else {
            n = snprintf(out, out_sz, "[--:--:--] ");
        }
#else
        if (localtime_r(&t, &tm_val) != NULL) {
            n = snprintf(out, out_sz, "[%02d:%02d:%02d] ",
                         tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
        } else {
            n = snprintf(out, out_sz, "[--:--:--] ");
        }
#endif
    } else {
        n = snprintf(out, out_sz, "[--:--:--] ");
    }

    if (n <= 0) {
        out[0] = '\0';
        return 0U;
    }
    return ((size_t)n >= out_sz) ? (out_sz - 1U) : (size_t)n;
}

size_t sd_log_strip_ansi(const char *in, size_t in_len, char *out, size_t out_sz)
{
    if (out == NULL || out_sz == 0U) {
        return 0U;
    }
    if (in == NULL || in_len == 0U) {
        out[0] = '\0';
        return 0U;
    }

    size_t j = 0U;
    size_t i = 0U;
    bool in_esc = false;
    while (i < in_len && j + 1U < out_sz) {
        unsigned char c = (unsigned char)in[i++];
        if (!in_esc) {
            if (c == 0x1BU && i < in_len && in[i] == '[') {
                in_esc = true;
                i++;
                continue;
            }
            if (c == 0x1BU) {
                continue;
            }
            out[j++] = (char)c;
        } else {
            if (c >= 0x40U && c <= 0x7EU) {
                in_esc = false;
            }
        }
    }
    out[j] = '\0';
    return j;
}

int sd_log_select_oldest_to_prune(const sd_log_file_info_t *files,
                                  int count,
                                  uint64_t max_total_bytes,
                                  const char *active_name)
{
    if (files == NULL || count <= 0) {
        return -1;
    }
    uint64_t total = 0ULL;
    for (int i = 0; i < count; i++) {
        total += (uint64_t)files[i].size_bytes;
    }
    if (total <= max_total_bytes) {
        return -1;
    }

    int oldest_idx = -1;
    for (int i = 0; i < count; i++) {
        if (active_name != NULL && active_name[0] != '\0' &&
            strcmp(files[i].name, active_name) == 0) {
            continue;
        }
        if (oldest_idx < 0 || is_file_older(files[i].name, files[oldest_idx].name)) {
            oldest_idx = i;
        }
    }
    return oldest_idx;
}

bool sd_log_service_build_file_path(const char *filename, char *out_path, size_t out_sz)
{
    if (!sd_log_is_safe_filename(filename) || out_path == NULL || out_sz == 0U) {
        return false;
    }
    const char *mp = storage_service_sdcard_get_mount_point();
    if (mp == NULL || mp[0] == '\0') {
        return false;
    }
    int n = snprintf(out_path, out_sz, "%s/" SD_LOG_DIR_NAME "/%s", mp, filename);
    if (n <= 0 || (size_t)n >= out_sz) {
        out_path[0] = '\0';
        return false;
    }
    return true;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "sd_log_service";

#if defined(CONFIG_IDF_TARGET_ESP32C6)
#define SD_LOG_ACTIVE_RING_SIZE SD_LOG_RING_SIZE_C6
#else
#define SD_LOG_ACTIVE_RING_SIZE SD_LOG_RING_SIZE_S3
#endif

#define SD_LOG_MAX_TRACKED_FILES 48
#define SD_LOG_DRAIN_CHUNK       1024U
#define SD_LOG_DIR_PATH_MAX      96U
#define SD_LOG_FULL_PATH_MAX     192U
#define SD_LOG_POWER_CSV_CAP     1024U
#define SD_LOG_POWER_HDR_CAP     256U

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t s_state_mutex = NULL;
static TaskHandle_t s_flush_task = NULL;
static vprintf_like_t s_orig_vprintf = NULL;
static bool s_hook_installed = false;
static sd_log_mirror_sink_t s_mirror_sink = NULL;

static uint8_t *s_ring = NULL;
static size_t s_ring_cap = 0U;
static size_t s_ring_head = 0U;
static size_t s_ring_tail = 0U;
static size_t s_ring_count = 0U;
static bool s_at_line_start = true;
static uint8_t s_drain_chunk[SD_LOG_DRAIN_CHUNK];

static char s_power_csv_buf[SD_LOG_POWER_CSV_CAP];
static size_t s_power_csv_len = 0U;
static char s_power_csv_header[SD_LOG_POWER_HDR_CAP];
static uint32_t s_total_flush_time_ms = 0U;

static volatile bool s_enabled = false;
static volatile bool s_paused_for_format = false;
static volatile bool s_stop_task_req = false;
static volatile bool s_rename_on_sync = false;
static volatile bool s_power_rename_on_sync = false;
static volatile int s_download_busy_count = 0;

static uint32_t s_boot_seq = 1U;
static uint16_t s_part_idx = 1U;
static uint32_t s_file_base_epoch = 0U;
static uint32_t s_active_file_size = 0U;
static uint16_t s_power_part_idx = 1U;
static uint32_t s_power_file_base_epoch = 0U;
static uint32_t s_power_active_size = 0U;
static uint32_t s_dropped_bytes = 0U;
static uint32_t s_written_bytes = 0U;
static uint32_t s_cached_file_count = 0U;
static uint32_t s_cached_total_bytes = 0U;
static bool s_dir_ready = false;
static bool s_stats_dirty = true;
static char s_active_file[SD_LOG_FILENAME_MAX] = {0};
static char s_power_active_file[SD_LOG_FILENAME_MAX] = {0};

static void lock_state(void)
{
    if (s_state_mutex == NULL) {
        s_state_mutex = xSemaphoreCreateMutex();
    }
    if (s_state_mutex != NULL) {
        (void)xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    }
}

static void unlock_state(void)
{
    if (s_state_mutex != NULL) {
        (void)xSemaphoreGive(s_state_mutex);
    }
}

static size_t ring_write_bytes_locked(const uint8_t *data, size_t len)
{
    if (s_ring == NULL || s_ring_cap == 0U || data == NULL || len == 0U) {
        return 0U;
    }
    size_t free_space = s_ring_cap - s_ring_count;
    size_t to_write = (len <= free_space) ? len : free_space;
    if (to_write < len) {
        s_dropped_bytes += (uint32_t)(len - to_write);
    }
    for (size_t i = 0; i < to_write; i++) {
        s_ring[s_ring_head] = data[i];
        s_ring_head = (s_ring_head + 1U) % s_ring_cap;
    }
    s_ring_count += to_write;
    return to_write;
}

static size_t ring_read_bytes_locked(uint8_t *out, size_t max_len)
{
    if (s_ring == NULL || s_ring_cap == 0U || out == NULL || max_len == 0U) {
        return 0U;
    }
    size_t to_read = (s_ring_count < max_len) ? s_ring_count : max_len;
    for (size_t i = 0; i < to_read; i++) {
        out[i] = s_ring[s_ring_tail];
        s_ring_tail = (s_ring_tail + 1U) % s_ring_cap;
    }
    s_ring_count -= to_read;
    return to_read;
}

static void enqueue_sd_text(const char *raw, size_t raw_len, uint32_t epoch_sec, bool clock_valid)
{
    char clean[192];
    size_t clean_len = sd_log_strip_ansi(raw, raw_len, clean, sizeof(clean));
    if (clean_len == 0U) {
        return;
    }

    char prefix[16];
    size_t prefix_len = sd_log_format_line_prefix(epoch_sec, clock_valid, prefix, sizeof(prefix));
    bool wake_task = false;
    TaskHandle_t task = NULL;

    portENTER_CRITICAL(&s_mux);
    if (s_enabled && !s_paused_for_format && s_ring != NULL && s_ring_cap > 0U) {
        size_t i = 0U;
        while (i < clean_len) {
            if (s_at_line_start && prefix_len > 0U) {
                (void)ring_write_bytes_locked((const uint8_t *)prefix, prefix_len);
                s_at_line_start = false;
            }
            size_t start = i;
            while (i < clean_len && clean[i] != '\n') {
                i++;
            }
            if (i < clean_len && clean[i] == '\n') {
                i++;
                (void)ring_write_bytes_locked((const uint8_t *)(clean + start), i - start);
                s_at_line_start = true;
            } else {
                (void)ring_write_bytes_locked((const uint8_t *)(clean + start), i - start);
            }
        }
        if (s_ring_count >= (s_ring_cap * 3U) / 4U && s_flush_task != NULL) {
            wake_task = true;
            task = s_flush_task;
        }
    }
    portEXIT_CRITICAL(&s_mux);

    if (wake_task && task != NULL) {
        xTaskNotifyGive(task);
    }
}

static int sd_log_vprintf_hook(const char *fmt, va_list args)
{
    char line[192];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(line, sizeof(line), fmt, copy);
    va_end(copy);

    if (n > 0) {
        size_t len = (size_t)n;
        if (len >= sizeof(line)) {
            len = sizeof(line) - 1U;
        }

        sd_log_mirror_sink_t sink = NULL;
        bool need_sd = false;
        portENTER_CRITICAL(&s_mux);
        sink = s_mirror_sink;
        need_sd = (s_enabled && !s_paused_for_format && s_ring != NULL);
        portEXIT_CRITICAL(&s_mux);

        if (sink != NULL) {
            sink((const uint8_t *)line, len);
        }

        /* Anti-reentrancia: ignora logs gerados pela propria task de flush */
        if (need_sd && xTaskGetCurrentTaskHandle() != s_flush_task) {
            time_t now = time(NULL);
            uint32_t epoch = (now > 0) ? (uint32_t)now : 0U;
            bool clk_ok = (epoch >= STORAGE_SERVICE_MIN_VALID_EPOCH);
            enqueue_sd_text(line, len, epoch, clk_ok);
        }
    }

    if (s_orig_vprintf != NULL) {
        return s_orig_vprintf(fmt, args);
    }
    return n;
}

static void install_hook_if_needed(void)
{
    if (!s_hook_installed) {
        s_orig_vprintf = esp_log_set_vprintf(sd_log_vprintf_hook);
        s_hook_installed = true;
    }
}

static void uninstall_hook_if_idle(void)
{
    bool idle = false;
    portENTER_CRITICAL(&s_mux);
    idle = (!s_enabled && s_mirror_sink == NULL);
    portEXIT_CRITICAL(&s_mux);
    if (idle && s_hook_installed) {
        (void)esp_log_set_vprintf(s_orig_vprintf != NULL ? s_orig_vprintf : vprintf);
        s_orig_vprintf = NULL;
        s_hook_installed = false;
    }
}

static bool get_logs_dir(char *out, size_t out_sz)
{
    const char *mp = storage_service_sdcard_get_mount_point();
    if (mp == NULL || mp[0] == '\0' || out == NULL || out_sz == 0U) {
        return false;
    }
    int n = snprintf(out, out_sz, "%s/" SD_LOG_DIR_NAME, mp);
    return (n > 0 && (size_t)n < out_sz);
}

static bool ensure_logs_dir_locked(void)
{
    char dir_path[SD_LOG_DIR_PATH_MAX];
    if (!get_logs_dir(dir_path, sizeof(dir_path))) {
        return false;
    }
    struct stat st;
    if (stat(dir_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            s_dir_ready = true;
            return true;
        }
        return false;
    }
    if (mkdir(dir_path, 0775) == 0 || errno == EEXIST) {
        s_dir_ready = true;
        return true;
    }
    return false;
}

static void sort_files(sd_log_file_info_t *files, int count)
{
    for (int i = 1; i < count; i++) {
        sd_log_file_info_t key = files[i];
        int j = i - 1;
        while (j >= 0 && is_file_older(key.name, files[j].name)) {
            files[j + 1] = files[j];
            j--;
        }
        files[j + 1] = key;
    }
}

static int scan_logs_dir_locked(sd_log_file_info_t *out_files, int max_files, uint64_t *out_total)
{
    uint64_t total = 0ULL;
    int count = 0;

    char dir_path[SD_LOG_DIR_PATH_MAX];
    if (!get_logs_dir(dir_path, sizeof(dir_path))) {
        if (out_total != NULL) {
            *out_total = 0ULL;
        }
        return 0;
    }

    DIR *dir = opendir(dir_path);
    if (dir == NULL) {
        if (out_total != NULL) {
            *out_total = 0ULL;
        }
        return 0;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!sd_log_is_safe_filename(ent->d_name)) {
            continue;
        }
        char full[SD_LOG_FULL_PATH_MAX];
        int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(full)) {
            continue;
        }
        struct stat st;
        uint32_t sz = 0U;
        if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            sz = (uint32_t)st.st_size;
        }
        total += (uint64_t)sz;
        if (out_files != NULL && count < max_files) {
            size_t nlen = strlen(ent->d_name);
            if (nlen >= sizeof(out_files[count].name)) {
                nlen = sizeof(out_files[count].name) - 1U;
            }
            memcpy(out_files[count].name, ent->d_name, nlen);
            out_files[count].name[nlen] = '\0';
            out_files[count].size_bytes = sz;
        }
        count++;
    }
    closedir(dir);

    int stored = (out_files != NULL) ? ((count < max_files) ? count : max_files) : 0;
    if (stored > 1) {
        sort_files(out_files, stored);
    }
    s_cached_file_count = (uint32_t)count;
    s_cached_total_bytes = (total > UINT32_MAX) ? UINT32_MAX : (uint32_t)total;
    s_stats_dirty = false;
    if (out_total != NULL) {
        *out_total = total;
    }
    return count;
}

static void prune_logs_locked(void)
{
    sd_log_file_info_t *files = (sd_log_file_info_t *)calloc(SD_LOG_MAX_TRACKED_FILES,
                                                             sizeof(sd_log_file_info_t));
    if (files == NULL) {
        (void)scan_logs_dir_locked(NULL, 0, NULL);
        return;
    }
    uint64_t total = 0ULL;
    int count = scan_logs_dir_locked(files, SD_LOG_MAX_TRACKED_FILES, &total);
    int stored = (count < SD_LOG_MAX_TRACKED_FILES) ? count : SD_LOG_MAX_TRACKED_FILES;

    uint64_t free_bytes = storage_service_sdcard_get_free_bytes();
    uint64_t limit = SD_LOG_MAX_TOTAL_BYTES;
    if (free_bytes < SD_LOG_MIN_FREE_BYTES && total > 0ULL) {
        uint64_t deficit = SD_LOG_MIN_FREE_BYTES - free_bytes;
        limit = (total > deficit) ? (total - deficit) : 0ULL;
    }

    char active_copy[SD_LOG_FILENAME_MAX];
    char power_active_copy[SD_LOG_FILENAME_MAX];
    lock_state();
    snprintf(active_copy, sizeof(active_copy), "%s", s_active_file);
    snprintf(power_active_copy, sizeof(power_active_copy), "%s", s_power_active_file);
    unlock_state();

    for (int iter = 0; iter < 8 && stored > 0; iter++) {
        int idx = -1;
        if (power_active_copy[0] != '\0') {
            uint64_t power_sz = 0ULL;
            int cand_count = 0;
            int cand_map[SD_LOG_MAX_TRACKED_FILES];
            sd_log_file_info_t *cands = (sd_log_file_info_t *)calloc((size_t)stored,
                                                                     sizeof(sd_log_file_info_t));
            if (cands != NULL) {
                for (int i = 0; i < stored; i++) {
                    if (strcmp(files[i].name, power_active_copy) == 0) {
                        power_sz += (uint64_t)files[i].size_bytes;
                        continue;
                    }
                    cands[cand_count] = files[i];
                    cand_map[cand_count] = i;
                    cand_count++;
                }
                uint64_t eff_limit = (limit > power_sz) ? (limit - power_sz) : 0ULL;
                int cidx = sd_log_select_oldest_to_prune(cands, cand_count, eff_limit, active_copy);
                if (cidx >= 0) {
                    idx = cand_map[cidx];
                }
                free(cands);
            } else {
                idx = sd_log_select_oldest_to_prune(files, stored, limit, active_copy);
            }
        } else {
            idx = sd_log_select_oldest_to_prune(files, stored, limit, active_copy);
        }
        if (idx < 0) {
            break;
        }
        char full[SD_LOG_FULL_PATH_MAX];
        if (sd_log_service_build_file_path(files[idx].name, full, sizeof(full))) {
            if (unlink(full) == 0) {
                uint32_t removed_sz = files[idx].size_bytes;
                if (total >= removed_sz) {
                    total -= removed_sz;
                }
                for (int j = idx; j < stored - 1; j++) {
                    files[j] = files[j + 1];
                }
                stored--;
                s_stats_dirty = true;
            } else {
                break;
            }
        } else {
            break;
        }
    }
    free(files);
    if (s_stats_dirty) {
        (void)scan_logs_dir_locked(NULL, 0, NULL);
    }
}

static bool is_power_csv_filename(const char *name)
{
    if (name == NULL) {
        return false;
    }
    size_t len = strlen(name);
    return (len > 4U && strcmp(name + (len - 4U), ".csv") == 0);
}

static void maybe_rename_active_on_sync_locked(void)
{
    if (!s_rename_on_sync && !s_power_rename_on_sync) {
        return;
    }
    time_t now = time(NULL);
    uint32_t epoch = (now > 0) ? (uint32_t)now : 0U;
    if (epoch < STORAGE_SERVICE_MIN_VALID_EPOCH) {
        return;
    }

    if (s_rename_on_sync) {
        s_rename_on_sync = false;
        lock_state();
        if (s_active_file[0] != '\0' && is_boot_filename(s_active_file) &&
            !is_power_csv_filename(s_active_file)) {
            char old_name[SD_LOG_FILENAME_MAX];
            snprintf(old_name, sizeof(old_name), "%s", s_active_file);
            uint16_t part = s_part_idx;
            unlock_state();

            char new_name[SD_LOG_FILENAME_MAX];
            if (sd_log_format_filename(epoch, s_boot_seq, part, new_name, sizeof(new_name))) {
                char old_path[SD_LOG_FULL_PATH_MAX];
                char new_path[SD_LOG_FULL_PATH_MAX];
                if (sd_log_service_build_file_path(old_name, old_path, sizeof(old_path)) &&
                    sd_log_service_build_file_path(new_name, new_path, sizeof(new_path)) &&
                    rename(old_path, new_path) == 0) {
                    lock_state();
                    snprintf(s_active_file, sizeof(s_active_file), "%s", new_name);
                    s_file_base_epoch = epoch;
                    unlock_state();
                }
            }
        } else {
            unlock_state();
        }
    }

    if (s_power_rename_on_sync) {
        s_power_rename_on_sync = false;
        lock_state();
        if (s_power_active_file[0] != '\0' && is_boot_filename(s_power_active_file) &&
            is_power_csv_filename(s_power_active_file)) {
            char old_name[SD_LOG_FILENAME_MAX];
            snprintf(old_name, sizeof(old_name), "%s", s_power_active_file);
            uint16_t part = s_power_part_idx;
            unlock_state();

            char new_name[SD_LOG_FILENAME_MAX];
            if (sd_log_format_power_filename(epoch, s_boot_seq, part, new_name, sizeof(new_name))) {
                char old_path[SD_LOG_FULL_PATH_MAX];
                char new_path[SD_LOG_FULL_PATH_MAX];
                if (sd_log_service_build_file_path(old_name, old_path, sizeof(old_path)) &&
                    sd_log_service_build_file_path(new_name, new_path, sizeof(new_path)) &&
                    rename(old_path, new_path) == 0) {
                    lock_state();
                    snprintf(s_power_active_file, sizeof(s_power_active_file), "%s", new_name);
                    s_power_file_base_epoch = epoch;
                    unlock_state();
                }
            }
        } else {
            unlock_state();
        }
    }
}

static bool ensure_power_active_file_locked(void)
{
    if (!ensure_logs_dir_locked()) {
        return false;
    }
    lock_state();
    bool need_new = (s_power_active_file[0] == '\0') || (s_power_active_size >= SD_LOG_MAX_FILE_BYTES);
    bool rotating = (s_power_active_file[0] != '\0') && (s_power_active_size >= SD_LOG_MAX_FILE_BYTES);
    if (need_new) {
        if (rotating) {
            s_power_part_idx++;
        } else {
            s_power_part_idx = 1U;
            time_t now = time(NULL);
            uint32_t epoch = (now > 0) ? (uint32_t)now : 0U;
            s_power_file_base_epoch = (epoch >= STORAGE_SERVICE_MIN_VALID_EPOCH) ? epoch : 0U;
        }
        char fname[SD_LOG_FILENAME_MAX];
        if (!sd_log_format_power_filename(s_power_file_base_epoch, s_boot_seq, s_power_part_idx,
                                          fname, sizeof(fname))) {
            unlock_state();
            return false;
        }
        snprintf(s_power_active_file, sizeof(s_power_active_file), "%s", fname);
        s_power_active_size = 0U;
        s_stats_dirty = true;
    }
    unlock_state();
    return true;
}

static bool ensure_active_file_locked(void)
{
    if (!ensure_logs_dir_locked()) {
        return false;
    }
    lock_state();
    bool need_new = (s_active_file[0] == '\0') || (s_active_file_size >= SD_LOG_MAX_FILE_BYTES);
    bool rotating = (s_active_file[0] != '\0') && (s_active_file_size >= SD_LOG_MAX_FILE_BYTES);
    if (need_new) {
        if (rotating) {
            s_part_idx++;
        } else {
            s_part_idx = 1U;
            time_t now = time(NULL);
            uint32_t epoch = (now > 0) ? (uint32_t)now : 0U;
            s_file_base_epoch = (epoch >= STORAGE_SERVICE_MIN_VALID_EPOCH) ? epoch : 0U;
        }
        char fname[SD_LOG_FILENAME_MAX];
        if (!sd_log_format_filename(s_file_base_epoch, s_boot_seq, s_part_idx, fname, sizeof(fname))) {
            unlock_state();
            return false;
        }
        snprintf(s_active_file, sizeof(s_active_file), "%s", fname);
        s_active_file_size = 0U;
        s_stats_dirty = true;
    }
    unlock_state();
    return true;
}

static void flush_power_csv_locked(bool *out_need_prune)
{
    size_t csv_len = 0U;
    portENTER_CRITICAL(&s_mux);
    csv_len = s_power_csv_len;
    portEXIT_CRITICAL(&s_mux);
    if (csv_len == 0U) {
        return;
    }
    if (!ensure_power_active_file_locked()) {
        return;
    }
    char fname[SD_LOG_FILENAME_MAX];
    uint32_t cur_sz = 0U;
    lock_state();
    snprintf(fname, sizeof(fname), "%s", s_power_active_file);
    cur_sz = s_power_active_size;
    unlock_state();

    char full[SD_LOG_FULL_PATH_MAX];
    if (!sd_log_service_build_file_path(fname, full, sizeof(full))) {
        return;
    }

    char local_hdr[SD_LOG_POWER_HDR_CAP];
    char local_buf[SD_LOG_POWER_CSV_CAP];
    size_t take_len = 0U;
    portENTER_CRITICAL(&s_mux);
    snprintf(local_hdr, sizeof(local_hdr), "%s", s_power_csv_header);
    take_len = s_power_csv_len;
    if (take_len > sizeof(local_buf)) {
        take_len = sizeof(local_buf);
    }
    if (take_len > 0U) {
        memcpy(local_buf, s_power_csv_buf, take_len);
        s_power_csv_len = 0U;
    }
    portEXIT_CRITICAL(&s_mux);

    if (take_len == 0U) {
        return;
    }

    FILE *fp = fopen(full, "a");
    if (fp == NULL) {
        return;
    }
    size_t total_written = 0U;
    if (cur_sz == 0U && local_hdr[0] != '\0') {
        size_t hlen = strlen(local_hdr);
        total_written += fwrite(local_hdr, 1U, hlen, fp);
        total_written += fwrite("\n", 1U, 1U, fp);
    }
    total_written += fwrite(local_buf, 1U, take_len, fp);
    (void)fflush(fp);
    (void)fclose(fp);

    lock_state();
    s_power_active_size += (uint32_t)total_written;
    s_written_bytes += (uint32_t)total_written;
    unlock_state();

    if (total_written > 0U) {
        s_stats_dirty = true;
        if (out_need_prune != NULL) {
            *out_need_prune = true;
        }
    }
}

static void flush_ring_to_sd(void)
{
    if (!s_enabled || s_paused_for_format || !storage_service_sdcard_is_mounted()) {
        return;
    }

    size_t pending = 0U;
    size_t pending_csv = 0U;
    portENTER_CRITICAL(&s_mux);
    pending = s_ring_count;
    pending_csv = s_power_csv_len;
    portEXIT_CRITICAL(&s_mux);

    if (pending == 0U && pending_csv == 0U && !s_rename_on_sync &&
        !s_power_rename_on_sync && !s_stats_dirty) {
        return;
    }

    if (!storage_service_sdcard_lock(1000)) {
        return;
    }

    int64_t t0_us = esp_timer_get_time();
    bool need_prune = false;

    maybe_rename_active_on_sync_locked();

    if (pending > 0U && ensure_active_file_locked()) {
        char fname[SD_LOG_FILENAME_MAX];
        lock_state();
        snprintf(fname, sizeof(fname), "%s", s_active_file);
        unlock_state();

        char full[SD_LOG_FULL_PATH_MAX];
        if (sd_log_service_build_file_path(fname, full, sizeof(full))) {
            FILE *fp = fopen(full, "a");
            if (fp != NULL) {
                size_t total_written = 0U;
                bool rotated = false;
                while (true) {
                    size_t got = 0U;
                    portENTER_CRITICAL(&s_mux);
                    got = ring_read_bytes_locked(s_drain_chunk, sizeof(s_drain_chunk));
                    portEXIT_CRITICAL(&s_mux);
                    if (got == 0U) {
                        break;
                    }
                    size_t w = fwrite(s_drain_chunk, 1U, got, fp);
                    total_written += w;
                    if (w < got) {
                        break;
                    }
                    if (s_active_file_size + (uint32_t)total_written >= SD_LOG_MAX_FILE_BYTES) {
                        rotated = true;
                        break;
                    }
                }
                (void)fflush(fp);
                (void)fclose(fp);

                lock_state();
                s_active_file_size += (uint32_t)total_written;
                s_written_bytes += (uint32_t)total_written;
                unlock_state();

                if (total_written > 0U) {
                    s_stats_dirty = true;
                }
                if (rotated || s_stats_dirty) {
                    need_prune = true;
                }
            }
        }
    }

    if (pending_csv > 0U) {
        flush_power_csv_locked(&need_prune);
    }

    if (need_prune) {
        prune_logs_locked();
    } else if (s_stats_dirty && ensure_logs_dir_locked()) {
        (void)scan_logs_dir_locked(NULL, 0, NULL);
    }

    int64_t dt_ms = (esp_timer_get_time() - t0_us) / 1000LL;
    if (dt_ms > 0) {
        portENTER_CRITICAL(&s_mux);
        s_total_flush_time_ms += (uint32_t)dt_ms;
        portEXIT_CRITICAL(&s_mux);
    }

    storage_service_sdcard_unlock();
}

static void sd_log_flush_task(void *arg)
{
    (void)arg;
    while (!s_stop_task_req) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SD_LOG_FLUSH_INTERVAL_MS));
        if (!s_stop_task_req) {
            flush_ring_to_sd();
        }
    }
    flush_ring_to_sd();
    s_flush_task = NULL;
    vTaskDelete(NULL);
}

static bool alloc_ring_if_needed(void)
{
    if (s_ring != NULL) {
        return true;
    }
    uint8_t *buf = (uint8_t *)calloc(SD_LOG_ACTIVE_RING_SIZE, 1U);
    if (buf == NULL) {
        return false;
    }
    portENTER_CRITICAL(&s_mux);
    s_ring = buf;
    s_ring_cap = SD_LOG_ACTIVE_RING_SIZE;
    s_ring_head = 0U;
    s_ring_tail = 0U;
    s_ring_count = 0U;
    s_at_line_start = true;
    portEXIT_CRITICAL(&s_mux);
    return true;
}

static void free_ring(void)
{
    uint8_t *buf = NULL;
    portENTER_CRITICAL(&s_mux);
    buf = s_ring;
    s_ring = NULL;
    s_ring_cap = 0U;
    s_ring_head = 0U;
    s_ring_tail = 0U;
    s_ring_count = 0U;
    s_at_line_start = true;
    portEXIT_CRITICAL(&s_mux);
    free(buf);
}

static void start_flush_task_if_needed(void)
{
    if (s_flush_task != NULL || !s_enabled) {
        return;
    }
    s_stop_task_req = false;
    (void)xTaskCreate(sd_log_flush_task, "sd_log_flush", 5120, NULL, 2, &s_flush_task);
}

static void stop_flush_task(void)
{
    if (s_flush_task == NULL) {
        return;
    }
    s_stop_task_req = true;
    xTaskNotifyGive(s_flush_task);
    int waited = 0;
    while (s_flush_task != NULL && waited < 2000) {
        vTaskDelay(pdMS_TO_TICKS(20));
        waited += 20;
    }
}

void sd_log_service_set_mirror_sink(sd_log_mirror_sink_t sink)
{
    if (sink != NULL) {
        portENTER_CRITICAL(&s_mux);
        s_mirror_sink = sink;
        portEXIT_CRITICAL(&s_mux);
        install_hook_if_needed();
    } else {
        portENTER_CRITICAL(&s_mux);
        s_mirror_sink = NULL;
        portEXIT_CRITICAL(&s_mux);
        uninstall_hook_if_idle();
    }
}

bool sd_log_service_boot_init(void)
{
    bool en = system_config_load_sd_log_enabled(false);
    if (!en) {
        return false;
    }
    if (!alloc_ring_if_needed()) {
        ESP_LOGE(TAG, "Failed allocating SD log ring buffer (%u B)", (unsigned)SD_LOG_ACTIVE_RING_SIZE);
        return false;
    }
    s_boot_seq = system_config_next_sd_log_boot_seq();
    s_active_file[0] = '\0';
    s_active_file_size = 0U;
    s_part_idx = 1U;
    s_power_active_file[0] = '\0';
    s_power_active_size = 0U;
    s_power_part_idx = 1U;
    s_power_file_base_epoch = 0U;
    s_power_csv_len = 0U;
    s_power_csv_header[0] = '\0';
    s_total_flush_time_ms = 0U;
    s_dropped_bytes = 0U;
    s_written_bytes = 0U;
    s_stats_dirty = true;
    s_enabled = true;
    install_hook_if_needed();
    ESP_LOGI(TAG, "SD log capture armed at boot (seq=%lu, ring=%u B)",
             (unsigned long)s_boot_seq, (unsigned)SD_LOG_ACTIVE_RING_SIZE);
    return true;
}

void sd_log_service_on_sd_ready(void)
{
    if (!s_enabled) {
        return;
    }
    start_flush_task_if_needed();
    if (s_flush_task != NULL) {
        xTaskNotifyGive(s_flush_task);
    }
}

bool sd_log_service_set_enabled(bool enabled)
{
    if (!system_config_save_sd_log_enabled(enabled)) {
        return false;
    }
    if (enabled == s_enabled) {
        return true;
    }
    if (enabled) {
        if (!alloc_ring_if_needed()) {
            return false;
        }
        s_boot_seq = system_config_next_sd_log_boot_seq();
        lock_state();
        s_active_file[0] = '\0';
        s_active_file_size = 0U;
        s_part_idx = 1U;
        s_power_active_file[0] = '\0';
        s_power_active_size = 0U;
        s_power_part_idx = 1U;
        s_power_file_base_epoch = 0U;
        s_dropped_bytes = 0U;
        s_written_bytes = 0U;
        s_stats_dirty = true;
        unlock_state();
        portENTER_CRITICAL(&s_mux);
        s_power_csv_len = 0U;
        s_power_csv_header[0] = '\0';
        portEXIT_CRITICAL(&s_mux);
        s_enabled = true;
        install_hook_if_needed();
        start_flush_task_if_needed();
        ESP_LOGI(TAG, "SD logging enabled (seq=%lu)", (unsigned long)s_boot_seq);
    } else {
        ESP_LOGI(TAG, "SD logging disabling...");
        sd_log_service_flush_now(1000);
        s_enabled = false;
        stop_flush_task();
        free_ring();
        uninstall_hook_if_idle();
    }
    return true;
}

bool sd_log_service_is_enabled(void)
{
    return s_enabled;
}

void sd_log_service_flush_now(uint32_t timeout_ms)
{
    if (!s_enabled || s_paused_for_format || s_flush_task == NULL) {
        return;
    }
    xTaskNotifyGive(s_flush_task);
    uint32_t waited = 0U;
    while (waited < timeout_ms) {
        size_t rem = 0U;
        size_t rem_csv = 0U;
        portENTER_CRITICAL(&s_mux);
        rem = s_ring_count;
        rem_csv = s_power_csv_len;
        portEXIT_CRITICAL(&s_mux);
        if (rem == 0U && rem_csv == 0U && !s_rename_on_sync && !s_power_rename_on_sync) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
        waited += 20U;
    }
}

void sd_log_service_notify_time_synced(void)
{
    if (s_enabled) {
        s_rename_on_sync = true;
        s_power_rename_on_sync = true;
        if (s_flush_task != NULL) {
            xTaskNotifyGive(s_flush_task);
        }
    }
}

void sd_log_service_append_power_csv(const char *csv_header, const char *csv_row)
{
    if (csv_row == NULL || csv_row[0] == '\0') {
        return;
    }
    size_t row_len = strlen(csv_row);
    bool wake_task = false;
    TaskHandle_t task = NULL;

    portENTER_CRITICAL(&s_mux);
    if (s_enabled && !s_paused_for_format) {
        if (csv_header != NULL && csv_header[0] != '\0' && s_power_csv_header[0] == '\0') {
            snprintf(s_power_csv_header, sizeof(s_power_csv_header), "%s", csv_header);
        }
        if (s_power_csv_len + row_len + 1U <= sizeof(s_power_csv_buf)) {
            memcpy(s_power_csv_buf + s_power_csv_len, csv_row, row_len);
            s_power_csv_len += row_len;
            s_power_csv_buf[s_power_csv_len++] = '\n';
        } else {
            s_dropped_bytes += (uint32_t)(row_len + 1U);
        }
        if (s_power_csv_len >= (sizeof(s_power_csv_buf) / 2U) && s_flush_task != NULL) {
            wake_task = true;
            task = s_flush_task;
        }
    }
    portEXIT_CRITICAL(&s_mux);

    if (wake_task && task != NULL) {
        xTaskNotifyGive(task);
    }
}

uint32_t sd_log_service_get_flush_time_ms(void)
{
    uint32_t ms = 0U;
    portENTER_CRITICAL(&s_mux);
    ms = s_total_flush_time_ms;
    portEXIT_CRITICAL(&s_mux);
    return ms;
}

void sd_log_service_pause_for_format(void)
{
    s_paused_for_format = true;
    stop_flush_task();
    lock_state();
    s_active_file[0] = '\0';
    s_active_file_size = 0U;
    s_power_active_file[0] = '\0';
    s_power_active_size = 0U;
    s_dir_ready = false;
    s_cached_file_count = 0U;
    s_cached_total_bytes = 0U;
    s_stats_dirty = true;
    unlock_state();
    portENTER_CRITICAL(&s_mux);
    s_power_csv_len = 0U;
    portEXIT_CRITICAL(&s_mux);
}

void sd_log_service_resume_after_format(void)
{
    s_paused_for_format = false;
    if (s_enabled) {
        start_flush_task_if_needed();
        if (s_flush_task != NULL) {
            xTaskNotifyGive(s_flush_task);
        }
    }
}

void sd_log_service_set_download_busy(bool busy)
{
    portENTER_CRITICAL(&s_mux);
    if (busy) {
        s_download_busy_count++;
    } else if (s_download_busy_count > 0) {
        s_download_busy_count--;
    }
    portEXIT_CRITICAL(&s_mux);
}

void sd_log_service_get_status(sd_log_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->enabled = s_enabled;
    out->sd_mounted = storage_service_sdcard_is_mounted();
    out->active = (s_enabled && !s_paused_for_format && out->sd_mounted && s_flush_task != NULL);
    lock_state();
    out->file_count = s_cached_file_count;
    out->total_bytes = s_cached_total_bytes;
    out->dropped_bytes = s_dropped_bytes;
    out->written_bytes = s_written_bytes;
    snprintf(out->active_file, sizeof(out->active_file), "%s", s_active_file);
    unlock_state();
}

int sd_log_service_list_files(sd_log_file_info_t *out_files,
                              int max_files,
                              uint64_t *out_total_bytes)
{
    if (!storage_service_sdcard_is_mounted()) {
        if (out_total_bytes != NULL) {
            *out_total_bytes = 0ULL;
        }
        return 0;
    }
    if (!storage_service_sdcard_lock(1500)) {
        if (out_total_bytes != NULL) {
            *out_total_bytes = 0ULL;
        }
        return 0;
    }
    int count = scan_logs_dir_locked(out_files, max_files, out_total_bytes);
    storage_service_sdcard_unlock();
    return count;
}

int sd_log_service_clear_all(void)
{
    portENTER_CRITICAL(&s_mux);
    bool busy = (s_download_busy_count > 0);
    portEXIT_CRITICAL(&s_mux);
    if (busy) {
        return -1;
    }
    if (!storage_service_sdcard_is_mounted()) {
        return 0;
    }
    if (!storage_service_sdcard_lock(2000)) {
        return -1;
    }

    char dir_path[SD_LOG_DIR_PATH_MAX];
    int deleted = 0;
    if (get_logs_dir(dir_path, sizeof(dir_path))) {
        DIR *dir = opendir(dir_path);
        if (dir != NULL) {
            struct dirent *ent;
            while ((ent = readdir(dir)) != NULL) {
                if (!sd_log_is_safe_filename(ent->d_name)) {
                    continue;
                }
                char full[SD_LOG_FULL_PATH_MAX];
                int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
                if (n > 0 && (size_t)n < sizeof(full) && unlink(full) == 0) {
                    deleted++;
                }
            }
            closedir(dir);
        }
    }

    lock_state();
    s_active_file[0] = '\0';
    s_active_file_size = 0U;
    s_power_active_file[0] = '\0';
    s_power_active_size = 0U;
    s_cached_file_count = 0U;
    s_cached_total_bytes = 0U;
    s_stats_dirty = false;
    unlock_state();
    portENTER_CRITICAL(&s_mux);
    s_power_csv_len = 0U;
    portEXIT_CRITICAL(&s_mux);

    storage_service_sdcard_unlock();
    return deleted;
}

#else
/* Stubs portaveis para HOST_TESTING e PC_SIMULATOR */
static bool s_mock_enabled = false;
static uint32_t s_mock_boot_seq = 0U;
static sd_log_mirror_sink_t s_mock_mirror = NULL;
static bool s_mock_dl_busy = false;
static bool s_mock_cleared = false;

void sd_log_service_set_mirror_sink(sd_log_mirror_sink_t sink)
{
    s_mock_mirror = sink;
    (void)s_mock_mirror;
}

bool sd_log_service_boot_init(void)
{
    s_mock_enabled = system_config_load_sd_log_enabled(false);
    if (s_mock_enabled) {
        s_mock_boot_seq = system_config_next_sd_log_boot_seq();
    }
    return s_mock_enabled;
}

void sd_log_service_on_sd_ready(void) {}

bool sd_log_service_set_enabled(bool enabled)
{
    if (!system_config_save_sd_log_enabled(enabled)) {
        return false;
    }
    s_mock_enabled = enabled;
    if (enabled && s_mock_boot_seq == 0U) {
        s_mock_boot_seq = system_config_next_sd_log_boot_seq();
    }
    return true;
}

bool sd_log_service_is_enabled(void)
{
    return s_mock_enabled;
}

void sd_log_service_flush_now(uint32_t timeout_ms)
{
    (void)timeout_ms;
}

void sd_log_service_notify_time_synced(void) {}
void sd_log_service_pause_for_format(void) {}
void sd_log_service_resume_after_format(void) {}

void sd_log_service_append_power_csv(const char *csv_header, const char *csv_row)
{
    (void)csv_header;
    (void)csv_row;
}

uint32_t sd_log_service_get_flush_time_ms(void)
{
    return 0U;
}

void sd_log_service_set_download_busy(bool busy)
{
    s_mock_dl_busy = busy;
}

void sd_log_service_get_status(sd_log_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->enabled = s_mock_enabled;
    out->sd_mounted = storage_service_sdcard_is_mounted();
    out->active = s_mock_enabled && out->sd_mounted;
#if defined(PC_SIMULATOR)
    if (!s_mock_cleared && out->sd_mounted) {
        out->file_count = 2U;
        out->total_bytes = 28672U;
        snprintf(out->active_file, sizeof(out->active_file), "sys_20261231_231000.log");
    }
#else
    (void)s_mock_cleared;
#endif
}

int sd_log_service_list_files(sd_log_file_info_t *out_files,
                              int max_files,
                              uint64_t *out_total_bytes)
{
#if defined(PC_SIMULATOR)
    if (s_mock_cleared || !storage_service_sdcard_is_mounted()) {
        if (out_total_bytes != NULL) {
            *out_total_bytes = 0ULL;
        }
        return 0;
    }
    if (out_files != NULL && max_files > 0) {
        snprintf(out_files[0].name, sizeof(out_files[0].name), "sys_20261231_220500.log");
        out_files[0].size_bytes = 12288U;
    }
    if (out_files != NULL && max_files > 1) {
        snprintf(out_files[1].name, sizeof(out_files[1].name), "sys_20261231_231000.log");
        out_files[1].size_bytes = 16384U;
    }
    if (out_total_bytes != NULL) {
        *out_total_bytes = 28672ULL;
    }
    return 2;
#else
    (void)out_files;
    (void)max_files;
    if (out_total_bytes != NULL) {
        *out_total_bytes = 0ULL;
    }
    return 0;
#endif
}

int sd_log_service_clear_all(void)
{
    if (s_mock_dl_busy) {
        return -1;
    }
    s_mock_cleared = true;
    return 2;
}
#endif
