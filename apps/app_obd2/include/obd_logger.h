#ifndef OBD_LOGGER_H
#define OBD_LOGGER_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OBD_LOG_CLEANUP_LOW_MB      384ULL
#define OBD_LOG_CLEANUP_CRITICAL_MB 64ULL

typedef enum {
    OBD_SD_ACTION_NONE = 0,
    OBD_SD_ACTION_CLEAN_UPLOADED_AND_UPLOAD = 1,
    OBD_SD_ACTION_CRITICAL_DELETE_PENDING = 2,
} obd_sd_action_t;

bool obd_logger_start(const char *google_drive_url);
void obd_logger_stop(void);
bool obd_logger_is_running(void);

void obd_logger_write_row(const char *pid, const char *desc, float value, const char *unit);
void obd_logger_on_time_synced(void);
bool obd_logger_trigger_upload(void);
bool obd_logger_test_apps_script(char *out_msg, size_t msg_sz);
int obd_logger_list_sd_files(char *out_buf, size_t buf_sz);

/* Helpers puros testaveis */
obd_sd_action_t obd_logger_eval_storage_action(uint64_t free_bytes);
size_t obd_logger_format_csv_row(uint32_t ts_epoch, const char *pid, const char *desc,
                                 float value, const char *unit, char *out_buf, size_t out_sz);
bool obd_logger_build_synced_filename(const char *mount_point, uint32_t epoch_sec,
                                      char *out_path, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif /* OBD_LOGGER_H */
