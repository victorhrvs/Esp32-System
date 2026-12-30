#ifndef OBD_LOGGER_H
#define OBD_LOGGER_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OBD_LOG_CLEANUP_LOW_MB      1024ULL
#define OBD_LOG_CLEANUP_CRITICAL_MB 64ULL
#define OBD_LOG_BATCH_BUF_SIZE      1024U
#define OBD_LOG_BATCH_FLUSH_MS      3000U
#define OBD_LOG_CSV_HEADER          "SECONDS,PID,DESCRICAO PID,VALUE,UNITS,LATITUDE,LONGTITUDE\n"

typedef enum {
    OBD_SD_ACTION_NONE = 0,
    OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD = 1,
    OBD_SD_ACTION_CRITICAL_DELETE_PENDING = 2,
} obd_sd_action_t;

typedef enum {
    OBD_SD_CLEANUP_NONE = 0,
    OBD_SD_CLEANUP_DELETE_UPLOADED = 1,
    OBD_SD_CLEANUP_TRIGGER_UPLOAD = 2,
    OBD_SD_CLEANUP_DELETE_PENDING_CRITICAL = 3,
} obd_sd_cleanup_action_t;

typedef void (*obd_async_status_cb_t)(const char *status_msg, bool done, bool ok, void *user_data);

bool obd_logger_start(const char *google_drive_url);
void obd_logger_stop(void);
bool obd_logger_is_running(void);

void obd_logger_write_row(const char *pid, const char *desc, float value, const char *unit);
void obd_logger_clear_active_file(void);
void obd_logger_on_time_synced(void);
void obd_logger_trigger_pending_uploads(void);
bool obd_logger_trigger_upload(void);
bool obd_logger_start_upload_async(obd_async_status_cb_t cb, void *user_data);
bool obd_logger_start_test_apps_script_async(obd_async_status_cb_t cb, void *user_data);
bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz);
int obd_logger_list_sd_files(char *out_buf, size_t buf_sz);
int obd_logger_upload_sd_files_count(void);
int obd_logger_get_stack_hwm_bytes(void);

/* Helpers puros testaveis */
obd_sd_action_t obd_logger_eval_storage_action(uint64_t free_bytes);
obd_sd_cleanup_action_t obd_logger_decide_sd_cleanup(uint64_t free_mb, bool has_uploaded, bool has_pending);
size_t obd_logger_format_csv_row(double seconds, const char *pid, const char *desc,
                                 float value, const char *unit,
                                 const char *lat, const char *lon,
                                 char *out_buf, size_t out_sz);
bool obd_logger_build_synced_filename(const char *mount_point, uint32_t epoch_sec,
                                      bool car_off, char *out_path, size_t out_sz);
bool obd_logger_build_renamed_path(const char *old_path, const char *mount_point,
                                   const char *new_time_str, char *out, size_t out_size);
size_t obd_logger_url_encode_filename(const char *filename, char *out, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif /* OBD_LOGGER_H */
