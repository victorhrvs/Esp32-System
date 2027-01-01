#ifndef SYSTEM_CONFIG_STORAGE_H
#define SYSTEM_CONFIG_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYSTEM_CONFIG_MAX_PAIRED_HIDS 4
#define SYSTEM_CONFIG_HID_NAME_LEN    32

#define SYSTEM_CONFIG_MAX_WIFI_NETWORKS 4
#define SYSTEM_CONFIG_WIFI_SSID_LEN     33
#define SYSTEM_CONFIG_WIFI_PASS_LEN     65

typedef struct {
    char ssid[SYSTEM_CONFIG_WIFI_SSID_LEN];
    char password[SYSTEM_CONFIG_WIFI_PASS_LEN];
} system_wifi_network_t;

typedef struct {
    uint8_t mac[6];
    uint8_t addr_type;
    uint8_t hid_type; /* 0=unknown, 1=keyboard, 2=mouse, 3=gamepad, 4=combo */
    char name[SYSTEM_CONFIG_HID_NAME_LEN];
} system_paired_hid_t;

bool system_config_is_valid_rotation(uint16_t rotation);
uint8_t system_config_clamp_brightness(int brightness);
bool system_config_is_valid_screen_timeout_s(uint16_t seconds);
bool system_config_is_valid_sleep_mode(uint8_t mode);

uint16_t system_config_load_rotation(uint16_t default_rotation);
bool system_config_save_rotation(uint16_t rotation);

bool system_config_load_auto_rotation(bool default_enabled);
bool system_config_save_auto_rotation(bool enabled);

uint8_t system_config_load_brightness(uint8_t default_brightness);
bool system_config_save_brightness(uint8_t brightness);

uint16_t system_config_load_screen_timeout_s(uint16_t default_seconds);
bool system_config_save_screen_timeout_s(uint16_t seconds);

bool system_config_load_pre_dim(bool default_enabled);
bool system_config_save_pre_dim(bool enabled);

uint8_t system_config_load_sleep_mode(uint8_t default_mode);
bool system_config_save_sleep_mode(uint8_t mode);

bool system_config_load_status_bat_pct(bool default_enabled);
bool system_config_save_status_bat_pct(bool enabled);

bool system_config_load_status_hide_inactive(bool default_enabled);
bool system_config_save_status_hide_inactive(bool enabled);

bool system_config_load_hid_auto_reconnect(bool default_enabled);
bool system_config_save_hid_auto_reconnect(bool enabled);

bool system_config_load_phone_sync_boot(bool default_enabled);
bool system_config_save_phone_sync_boot(bool enabled);

bool system_config_load_sd_log_enabled(bool default_enabled);
bool system_config_save_sd_log_enabled(bool enabled);
uint32_t system_config_next_sd_log_boot_seq(void);

bool system_config_load_softap_pass(char *out, size_t out_sz);
bool system_config_save_softap_pass(const char *pass);
bool system_config_clear_softap_pass(void);

uint32_t system_config_load_last_epoch(uint32_t default_epoch);
bool system_config_save_last_epoch(uint32_t epoch_sec);

uint8_t system_config_load_theme(uint8_t default_theme);
bool system_config_save_theme(uint8_t theme_id);

int system_config_load_paired_hids(system_paired_hid_t *out_list, int max_items);
bool system_config_upsert_paired_hid(const system_paired_hid_t *item);
bool system_config_remove_paired_hid(const uint8_t mac[6]);
bool system_config_clear_paired_hids(void);

int system_config_load_wifi_networks(system_wifi_network_t *out_list, int max_items);
bool system_config_upsert_wifi_network(const char *ssid, const char *password);
bool system_config_remove_wifi_network(const char *ssid);
bool system_config_clear_wifi_networks(void);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_CONFIG_STORAGE_H */
