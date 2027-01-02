#ifndef SD_LOG_SERVICE_H
#define SD_LOG_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SD_LOG_DIR_NAME          "logs"
#define SD_LOG_FILENAME_MAX      64U
#define SD_LOG_MAX_FILE_BYTES    (512U * 1024U)
#define SD_LOG_MAX_TOTAL_BYTES   (10U * 1024U * 1024U)
#define SD_LOG_MIN_FREE_BYTES    (10U * 1024U * 1024U)
#define SD_LOG_FLUSH_INTERVAL_MS 5000U
#define SD_LOG_RING_SIZE_S3      16384U
#define SD_LOG_RING_SIZE_C6      8192U

typedef struct {
    char name[SD_LOG_FILENAME_MAX];
    uint32_t size_bytes;
} sd_log_file_info_t;

typedef struct {
    bool enabled;
    bool active;
    bool sd_mounted;
    uint32_t file_count;
    uint32_t total_bytes;
    uint32_t dropped_bytes;
    uint32_t written_bytes;
    char active_file[SD_LOG_FILENAME_MAX];
} sd_log_status_t;

typedef void (*sd_log_mirror_sink_t)(const uint8_t *data, size_t len);

/* Funcoes puras testaveis em host/Unity */
bool sd_log_is_safe_filename(const char *name);
bool sd_log_format_filename(uint32_t epoch_sec,
                            uint32_t boot_seq,
                            uint16_t part_idx,
                            char *out,
                            size_t out_sz);
bool sd_log_format_power_filename(uint32_t epoch_sec,
                                  uint32_t boot_seq,
                                  uint16_t part_idx,
                                  char *out,
                                  size_t out_sz);
size_t sd_log_format_line_prefix(uint32_t epoch_sec,
                                 bool clock_valid,
                                 char *out,
                                 size_t out_sz);
size_t sd_log_strip_ansi(const char *in, size_t in_len, char *out, size_t out_sz);
int sd_log_select_oldest_to_prune(const sd_log_file_info_t *files,
                                  int count,
                                  uint64_t max_total_bytes,
                                  const char *active_name);

/* Tee central de esp_log_set_vprintf (unico dono do hook) */
void sd_log_service_set_mirror_sink(sd_log_mirror_sink_t sink);

/* Ciclo de vida */
bool sd_log_service_boot_init(void);
void sd_log_service_on_sd_ready(void);
bool sd_log_service_set_enabled(bool enabled);
bool sd_log_service_is_enabled(void);
void sd_log_service_flush_now(uint32_t timeout_ms);
void sd_log_service_notify_time_synced(void);
void sd_log_service_pause_for_format(void);
void sd_log_service_resume_after_format(void);

/* Telemetria de bateria em CSV separado (/sdcard/logs/power_*.csv) */
void sd_log_service_append_power_csv(const char *csv_header, const char *csv_row);
uint32_t sd_log_service_get_flush_time_ms(void);

/* Protecao contra limpeza durante download HTTP */
void sd_log_service_set_download_busy(bool busy);

/* Consulta e gestao de arquivos em /sdcard/logs/ */
void sd_log_service_get_status(sd_log_status_t *out);
int sd_log_service_list_files(sd_log_file_info_t *out_files,
                              int max_files,
                              uint64_t *out_total_bytes);
int sd_log_service_clear_all(void);
bool sd_log_service_build_file_path(const char *filename, char *out_path, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif /* SD_LOG_SERVICE_H */
