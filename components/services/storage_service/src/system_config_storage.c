#include "system_config_storage.h"
#include "esp_log.h"
#include <string.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static const char *TAG = "sys_cfg_storage";
#endif

#define SYS_CFG_NAMESPACE        "sys_cfg"
#define SYS_CFG_KEY_ROTATION     "rotation"
#define SYS_CFG_KEY_AUTO_ROT     "auto_rot"
#define SYS_CFG_KEY_BRIGHTNESS   "brightness"
#define SYS_CFG_KEY_SCR_TIMEOUT  "scr_tout"
#define SYS_CFG_KEY_PRE_DIM      "pre_dim"
#define SYS_CFG_KEY_SLEEP_MODE   "sleep_md"
#define SYS_CFG_KEY_SB_BAT_PCT   "sb_batpct"
#define SYS_CFG_KEY_SB_HIDE_IN   "sb_hidein"
#define SYS_CFG_KEY_HID_AUTORECO "hid_autorec"
#define SYS_CFG_KEY_PHONE_SYNC   "phone_sync"
#define SYS_CFG_KEY_SD_LOG_EN    "sd_log_en"
#define SYS_CFG_KEY_SD_LOG_SEQ   "sd_log_seq"
#define SYS_CFG_KEY_AP_PASS      "ap_pass"
#define SYS_CFG_KEY_LAST_EPOCH   "last_ts"
#define SYS_CFG_KEY_UI_THEME     "ui_theme"
#define SYS_CFG_KEY_HID_LIST     "hid_paired"
#define SYS_CFG_KEY_WIFI_LIST    "wifi_nets"
#define SYS_CFG_MIN_VALID_EPOCH  1767225600U /* 2026-01-01 00:00:00 UTC */

typedef struct {
    uint8_t count;
    system_paired_hid_t items[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
} paired_hid_blob_t;

typedef struct {
    uint8_t count;
    system_wifi_network_t items[SYSTEM_CONFIG_MAX_WIFI_NETWORKS];
} wifi_list_blob_t;

bool system_config_is_valid_rotation(uint16_t rotation)
{
    return (rotation == 0U || rotation == 90U || rotation == 180U || rotation == 270U);
}

uint8_t system_config_clamp_brightness(int brightness)
{
    if (brightness < 1) {
        return 1U;
    }
    if (brightness > 100) {
        return 100U;
    }
    return (uint8_t)brightness;
}

bool system_config_is_valid_screen_timeout_s(uint16_t seconds)
{
    return (seconds == 0U || seconds == 15U || seconds == 30U ||
            seconds == 60U || seconds == 120U || seconds == 300U);
}

bool system_config_is_valid_sleep_mode(uint8_t mode)
{
    return (mode <= 2U);
}

static bool is_valid_softap_pass(const char *pass)
{
    if (pass == NULL) {
        return false;
    }
    size_t len = strlen(pass);
    return (len >= 8U && len <= 63U);
}

static bool mac_is_zero(const uint8_t mac[6])
{
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0) {
            return false;
        }
    }
    return true;
}

static void blob_upsert(paired_hid_blob_t *blob, const system_paired_hid_t *item)
{
    int idx = -1;
    for (int i = 0; i < (int)blob->count && i < SYSTEM_CONFIG_MAX_PAIRED_HIDS; i++) {
        if (memcmp(blob->items[i].mac, item->mac, 6) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (blob->count < SYSTEM_CONFIG_MAX_PAIRED_HIDS) {
            idx = (int)blob->count++;
        } else {
            /* Evict oldest (index 0) and shift left */
            memmove(&blob->items[0], &blob->items[1],
                    (SYSTEM_CONFIG_MAX_PAIRED_HIDS - 1) * sizeof(system_paired_hid_t));
            idx = SYSTEM_CONFIG_MAX_PAIRED_HIDS - 1;
        }
    }
    blob->items[idx] = *item;
    blob->items[idx].name[SYSTEM_CONFIG_HID_NAME_LEN - 1] = '\0';
}

static bool blob_remove(paired_hid_blob_t *blob, const uint8_t mac[6])
{
    for (int i = 0; i < (int)blob->count && i < SYSTEM_CONFIG_MAX_PAIRED_HIDS; i++) {
        if (memcmp(blob->items[i].mac, mac, 6) == 0) {
            for (int j = i; j < (int)blob->count - 1; j++) {
                blob->items[j] = blob->items[j + 1];
            }
            blob->count--;
            memset(&blob->items[blob->count], 0, sizeof(system_paired_hid_t));
            return true;
        }
    }
    return false;
}

static bool wifi_blob_upsert(wifi_list_blob_t *blob, const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    size_t ssid_len = strlen(ssid);
    if (ssid_len >= SYSTEM_CONFIG_WIFI_SSID_LEN) {
        return false;
    }
    const char *pass = (password != NULL) ? password : "";
    size_t pass_len = strlen(pass);
    if (pass_len > 63U) {
        return false;
    }

    int idx = -1;
    for (int i = 0; i < (int)blob->count && i < SYSTEM_CONFIG_MAX_WIFI_NETWORKS; i++) {
        if (strcmp(blob->items[i].ssid, ssid) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (blob->count < SYSTEM_CONFIG_MAX_WIFI_NETWORKS) {
            idx = (int)blob->count++;
        } else {
            memmove(&blob->items[0], &blob->items[1],
                    (SYSTEM_CONFIG_MAX_WIFI_NETWORKS - 1) * sizeof(system_wifi_network_t));
            idx = SYSTEM_CONFIG_MAX_WIFI_NETWORKS - 1;
        }
    }
    memset(&blob->items[idx], 0, sizeof(system_wifi_network_t));
    memcpy(blob->items[idx].ssid, ssid, ssid_len);
    if (pass_len > 0U) {
        memcpy(blob->items[idx].password, pass, pass_len);
    }
    return true;
}

static bool wifi_blob_remove(wifi_list_blob_t *blob, const char *ssid)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    for (int i = 0; i < (int)blob->count && i < SYSTEM_CONFIG_MAX_WIFI_NETWORKS; i++) {
        if (strcmp(blob->items[i].ssid, ssid) == 0) {
            for (int j = i; j < (int)blob->count - 1; j++) {
                blob->items[j] = blob->items[j + 1];
            }
            blob->count--;
            memset(&blob->items[blob->count], 0, sizeof(system_wifi_network_t));
            return true;
        }
    }
    return false;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "nvs.h"

static bool load_blob_nvs(paired_hid_blob_t *blob)
{
    memset(blob, 0, sizeof(*blob));
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*blob);
    err = nvs_get_blob(handle, SYS_CFG_KEY_HID_LIST, blob, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(*blob) || blob->count > SYSTEM_CONFIG_MAX_PAIRED_HIDS) {
        memset(blob, 0, sizeof(*blob));
        return false;
    }
    return true;
}

static bool save_blob_nvs(const paired_hid_blob_t *blob)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, SYS_CFG_KEY_HID_LIST, blob, sizeof(*blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving paired HIDs: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint16_t system_config_load_rotation(uint16_t default_rotation)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_rotation;
    }

    uint16_t val = default_rotation;
    err = nvs_get_u16(handle, SYS_CFG_KEY_ROTATION, &val);
    nvs_close(handle);

    if (err != ESP_OK || !system_config_is_valid_rotation(val)) {
        return default_rotation;
    }
    ESP_LOGI(TAG, "Rotation loaded from NVS: %u", val);
    return val;
}

bool system_config_save_rotation(uint16_t rotation)
{
    if (!system_config_is_valid_rotation(rotation)) {
        ESP_LOGE(TAG, "Invalid rotation: %u", rotation);
        return false;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u16(handle, SYS_CFG_KEY_ROTATION, rotation);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving rotation: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "Rotation saved to NVS: %u", rotation);
    return true;
}

bool system_config_load_auto_rotation(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_AUTO_ROT, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_auto_rotation(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_AUTO_ROT, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving auto_rot: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint8_t system_config_load_brightness(uint8_t default_brightness)
{
    uint8_t fallback = system_config_clamp_brightness(default_brightness);
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return fallback;
    }

    uint8_t val = fallback;
    err = nvs_get_u8(handle, SYS_CFG_KEY_BRIGHTNESS, &val);
    nvs_close(handle);

    if (err != ESP_OK || val < 1U || val > 100U) {
        return fallback;
    }
    ESP_LOGI(TAG, "Brightness loaded from NVS: %u%%", val);
    return val;
}

bool system_config_save_brightness(uint8_t brightness)
{
    uint8_t clamped = system_config_clamp_brightness(brightness);
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u8(handle, SYS_CFG_KEY_BRIGHTNESS, clamped);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving brightness: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint16_t system_config_load_screen_timeout_s(uint16_t default_seconds)
{
    uint16_t fallback = system_config_is_valid_screen_timeout_s(default_seconds) ? default_seconds : 30U;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return fallback;
    }
    uint16_t val = fallback;
    err = nvs_get_u16(handle, SYS_CFG_KEY_SCR_TIMEOUT, &val);
    nvs_close(handle);
    if (err != ESP_OK || !system_config_is_valid_screen_timeout_s(val)) {
        return fallback;
    }
    return val;
}

bool system_config_save_screen_timeout_s(uint16_t seconds)
{
    if (!system_config_is_valid_screen_timeout_s(seconds)) {
        ESP_LOGE(TAG, "Invalid screen timeout: %u", (unsigned)seconds);
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u16(handle, SYS_CFG_KEY_SCR_TIMEOUT, seconds);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving scr_tout: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_pre_dim(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_PRE_DIM, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_pre_dim(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_PRE_DIM, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving pre_dim: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint8_t system_config_load_sleep_mode(uint8_t default_mode)
{
    uint8_t fallback = system_config_is_valid_sleep_mode(default_mode) ? default_mode : 0U;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return fallback;
    }
    uint8_t val = fallback;
    err = nvs_get_u8(handle, SYS_CFG_KEY_SLEEP_MODE, &val);
    nvs_close(handle);
    if (err != ESP_OK || !system_config_is_valid_sleep_mode(val)) {
        return fallback;
    }
    return val;
}

bool system_config_save_sleep_mode(uint8_t mode)
{
    if (!system_config_is_valid_sleep_mode(mode)) {
        ESP_LOGE(TAG, "Invalid sleep mode: %u", (unsigned)mode);
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_SLEEP_MODE, mode);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving sleep_md: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_status_bat_pct(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_SB_BAT_PCT, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_status_bat_pct(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_SB_BAT_PCT, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving sb_batpct: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_status_hide_inactive(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_SB_HIDE_IN, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_status_hide_inactive(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_SB_HIDE_IN, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving sb_hidein: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_hid_auto_reconnect(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_HID_AUTORECO, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_hid_auto_reconnect(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_HID_AUTORECO, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving hid_autorec: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_phone_sync_boot(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_PHONE_SYNC, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_phone_sync_boot(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_PHONE_SYNC, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving phone_sync: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_load_sd_log_enabled(bool default_enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    uint8_t val = default_enabled ? 1U : 0U;
    err = nvs_get_u8(handle, SYS_CFG_KEY_SD_LOG_EN, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return default_enabled;
    }
    return val != 0U;
}

bool system_config_save_sd_log_enabled(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_SD_LOG_EN, enabled ? 1U : 0U);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving sd_log_en: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint32_t system_config_next_sd_log_boot_seq(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return 1U;
    }
    uint32_t seq = 0U;
    (void)nvs_get_u32(handle, SYS_CFG_KEY_SD_LOG_SEQ, &seq);
    seq++;
    if (seq == 0U) {
        seq = 1U;
    }
    err = nvs_set_u32(handle, SYS_CFG_KEY_SD_LOG_SEQ, seq);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving sd_log_seq: %s", esp_err_to_name(err));
    }
    return seq;
}

bool system_config_load_softap_pass(char *out, size_t out_sz)
{
    if (out == NULL || out_sz < 9U) {
        return false;
    }
    out[0] = '\0';
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }
    char buf[65] = {0};
    size_t len = sizeof(buf);
    err = nvs_get_str(handle, SYS_CFG_KEY_AP_PASS, buf, &len);
    nvs_close(handle);
    if (err != ESP_OK || !is_valid_softap_pass(buf)) {
        return false;
    }
    size_t slen = strlen(buf);
    if (slen + 1U > out_sz) {
        return false;
    }
    memcpy(out, buf, slen + 1U);
    return true;
}

bool system_config_save_softap_pass(const char *pass)
{
    if (!is_valid_softap_pass(pass)) {
        ESP_LOGE(TAG, "Invalid SoftAP password length");
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_str(handle, SYS_CFG_KEY_AP_PASS, pass);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving ap_pass: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_clear_softap_pass(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return false;
    }
    err = nvs_erase_key(handle, SYS_CFG_KEY_AP_PASS);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return (err == ESP_OK);
}

uint32_t system_config_load_last_epoch(uint32_t default_epoch)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_epoch;
    }
    uint32_t val = default_epoch;
    err = nvs_get_u32(handle, SYS_CFG_KEY_LAST_EPOCH, &val);
    nvs_close(handle);
    if (err != ESP_OK || val < SYS_CFG_MIN_VALID_EPOCH) {
        return default_epoch;
    }
    return val;
}

uint8_t system_config_load_theme(uint8_t default_theme)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return default_theme;
    }
    uint8_t val = default_theme;
    err = nvs_get_u8(handle, SYS_CFG_KEY_UI_THEME, &val);
    nvs_close(handle);
    return (err == ESP_OK) ? val : default_theme;
}

bool system_config_save_theme(uint8_t theme_id)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, SYS_CFG_KEY_UI_THEME, theme_id);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving ui_theme: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool system_config_save_last_epoch(uint32_t epoch_sec)
{
    if (epoch_sec < SYS_CFG_MIN_VALID_EPOCH) {
        return false;
    }
    uint32_t cur = system_config_load_last_epoch(0U);
    if (cur >= epoch_sec || (epoch_sec - cur) < 60U) {
        return true;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u32(handle, SYS_CFG_KEY_LAST_EPOCH, epoch_sec);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving last_ts: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

int system_config_load_paired_hids(system_paired_hid_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    paired_hid_blob_t blob;
    (void)load_blob_nvs(&blob);
    int n = (int)blob.count < max_items ? (int)blob.count : max_items;
    if (n > 0) {
        memcpy(out_list, blob.items, (size_t)n * sizeof(system_paired_hid_t));
    }
    return n;
}

bool system_config_upsert_paired_hid(const system_paired_hid_t *item)
{
    if (item == NULL || mac_is_zero(item->mac)) {
        return false;
    }
    paired_hid_blob_t blob;
    (void)load_blob_nvs(&blob);
    blob_upsert(&blob, item);
    return save_blob_nvs(&blob);
}

bool system_config_remove_paired_hid(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    paired_hid_blob_t blob;
    if (!load_blob_nvs(&blob)) {
        return false;
    }
    if (!blob_remove(&blob, mac)) {
        return false;
    }
    return save_blob_nvs(&blob);
}

bool system_config_clear_paired_hids(void)
{
    paired_hid_blob_t blob;
    memset(&blob, 0, sizeof(blob));
    return save_blob_nvs(&blob);
}

static bool load_wifi_blob_nvs(wifi_list_blob_t *blob)
{
    memset(blob, 0, sizeof(*blob));
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*blob);
    err = nvs_get_blob(handle, SYS_CFG_KEY_WIFI_LIST, blob, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(*blob) || blob->count > SYSTEM_CONFIG_MAX_WIFI_NETWORKS) {
        memset(blob, 0, sizeof(*blob));
        return false;
    }
    return true;
}

static bool save_wifi_blob_nvs(const wifi_list_blob_t *blob)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(SYS_CFG_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, SYS_CFG_KEY_WIFI_LIST, blob, sizeof(*blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving Wi-Fi list: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

int system_config_load_wifi_networks(system_wifi_network_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    wifi_list_blob_t blob;
    (void)load_wifi_blob_nvs(&blob);
    int n = (int)blob.count < max_items ? (int)blob.count : max_items;
    if (n > 0) {
        memcpy(out_list, blob.items, (size_t)n * sizeof(system_wifi_network_t));
    }
    return n;
}

bool system_config_upsert_wifi_network(const char *ssid, const char *password)
{
    wifi_list_blob_t blob;
    (void)load_wifi_blob_nvs(&blob);
    if (!wifi_blob_upsert(&blob, ssid, password)) {
        return false;
    }
    return save_wifi_blob_nvs(&blob);
}

bool system_config_remove_wifi_network(const char *ssid)
{
    wifi_list_blob_t blob;
    if (!load_wifi_blob_nvs(&blob)) {
        return false;
    }
    if (!wifi_blob_remove(&blob, ssid)) {
        return false;
    }
    return save_wifi_blob_nvs(&blob);
}

bool system_config_clear_wifi_networks(void)
{
    wifi_list_blob_t blob;
    memset(&blob, 0, sizeof(blob));
    return save_wifi_blob_nvs(&blob);
}
#else
static uint16_t s_mock_rot = 90U;
static bool s_mock_auto_rot = false;
static bool s_mock_auto_rot_set = false;
static uint8_t s_mock_bright = 60U;
static uint16_t s_mock_scr_timeout_s = 30U;
static bool s_mock_scr_timeout_set = false;
static bool s_mock_pre_dim = true;
static bool s_mock_pre_dim_set = false;
static uint8_t s_mock_sleep_mode = 0U;
static bool s_mock_sleep_mode_set = false;
static bool s_mock_sb_bat_pct = true;
static bool s_mock_sb_bat_pct_set = false;
static bool s_mock_sb_hide_in = false;
static bool s_mock_sb_hide_in_set = false;
static bool s_mock_hid_autorec = false;
static bool s_mock_hid_autorec_set = false;
static bool s_mock_phone_sync = false;
static bool s_mock_phone_sync_set = false;
static bool s_mock_sd_log_en = false;
static bool s_mock_sd_log_en_set = false;
static uint32_t s_mock_sd_log_seq = 0U;
static char s_mock_ap_pass[65] = {0};
static uint32_t s_mock_last_epoch = 0U;
static uint8_t s_mock_ui_theme = 0U;
static bool s_mock_ui_theme_set = false;
static paired_hid_blob_t s_mock_hid_blob = {0};
static wifi_list_blob_t s_mock_wifi_blob = {0};

uint16_t system_config_load_rotation(uint16_t default_rotation)
{
    return system_config_is_valid_rotation(s_mock_rot) ? s_mock_rot : default_rotation;
}

bool system_config_save_rotation(uint16_t rotation)
{
    if (!system_config_is_valid_rotation(rotation)) {
        return false;
    }
    s_mock_rot = rotation;
    return true;
}

bool system_config_load_auto_rotation(bool default_enabled)
{
    return s_mock_auto_rot_set ? s_mock_auto_rot : default_enabled;
}

bool system_config_save_auto_rotation(bool enabled)
{
    s_mock_auto_rot = enabled;
    s_mock_auto_rot_set = true;
    return true;
}

uint8_t system_config_load_brightness(uint8_t default_brightness)
{
    (void)default_brightness;
    return s_mock_bright;
}

bool system_config_save_brightness(uint8_t brightness)
{
    s_mock_bright = system_config_clamp_brightness(brightness);
    return true;
}

uint16_t system_config_load_screen_timeout_s(uint16_t default_seconds)
{
    if (s_mock_scr_timeout_set && system_config_is_valid_screen_timeout_s(s_mock_scr_timeout_s)) {
        return s_mock_scr_timeout_s;
    }
    return system_config_is_valid_screen_timeout_s(default_seconds) ? default_seconds : 30U;
}

bool system_config_save_screen_timeout_s(uint16_t seconds)
{
    if (!system_config_is_valid_screen_timeout_s(seconds)) {
        return false;
    }
    s_mock_scr_timeout_s = seconds;
    s_mock_scr_timeout_set = true;
    return true;
}

bool system_config_load_pre_dim(bool default_enabled)
{
    return s_mock_pre_dim_set ? s_mock_pre_dim : default_enabled;
}

bool system_config_save_pre_dim(bool enabled)
{
    s_mock_pre_dim = enabled;
    s_mock_pre_dim_set = true;
    return true;
}

uint8_t system_config_load_sleep_mode(uint8_t default_mode)
{
    if (s_mock_sleep_mode_set && system_config_is_valid_sleep_mode(s_mock_sleep_mode)) {
        return s_mock_sleep_mode;
    }
    return system_config_is_valid_sleep_mode(default_mode) ? default_mode : 0U;
}

bool system_config_save_sleep_mode(uint8_t mode)
{
    if (!system_config_is_valid_sleep_mode(mode)) {
        return false;
    }
    s_mock_sleep_mode = mode;
    s_mock_sleep_mode_set = true;
    return true;
}

bool system_config_load_status_bat_pct(bool default_enabled)
{
    return s_mock_sb_bat_pct_set ? s_mock_sb_bat_pct : default_enabled;
}

bool system_config_save_status_bat_pct(bool enabled)
{
    s_mock_sb_bat_pct = enabled;
    s_mock_sb_bat_pct_set = true;
    return true;
}

bool system_config_load_status_hide_inactive(bool default_enabled)
{
    return s_mock_sb_hide_in_set ? s_mock_sb_hide_in : default_enabled;
}

bool system_config_save_status_hide_inactive(bool enabled)
{
    s_mock_sb_hide_in = enabled;
    s_mock_sb_hide_in_set = true;
    return true;
}

bool system_config_load_hid_auto_reconnect(bool default_enabled)
{
    return s_mock_hid_autorec_set ? s_mock_hid_autorec : default_enabled;
}

bool system_config_save_hid_auto_reconnect(bool enabled)
{
    s_mock_hid_autorec = enabled;
    s_mock_hid_autorec_set = true;
    return true;
}

bool system_config_load_phone_sync_boot(bool default_enabled)
{
    return s_mock_phone_sync_set ? s_mock_phone_sync : default_enabled;
}

bool system_config_save_phone_sync_boot(bool enabled)
{
    s_mock_phone_sync = enabled;
    s_mock_phone_sync_set = true;
    return true;
}

bool system_config_load_sd_log_enabled(bool default_enabled)
{
    return s_mock_sd_log_en_set ? s_mock_sd_log_en : default_enabled;
}

bool system_config_save_sd_log_enabled(bool enabled)
{
    s_mock_sd_log_en = enabled;
    s_mock_sd_log_en_set = true;
    return true;
}

uint32_t system_config_next_sd_log_boot_seq(void)
{
    s_mock_sd_log_seq++;
    if (s_mock_sd_log_seq == 0U) {
        s_mock_sd_log_seq = 1U;
    }
    return s_mock_sd_log_seq;
}

bool system_config_load_softap_pass(char *out, size_t out_sz)
{
    if (out == NULL || out_sz < 9U) {
        return false;
    }
    if (!is_valid_softap_pass(s_mock_ap_pass)) {
        out[0] = '\0';
        return false;
    }
    size_t len = strlen(s_mock_ap_pass);
    if (len + 1U > out_sz) {
        out[0] = '\0';
        return false;
    }
    memcpy(out, s_mock_ap_pass, len + 1U);
    return true;
}

bool system_config_save_softap_pass(const char *pass)
{
    if (!is_valid_softap_pass(pass)) {
        return false;
    }
    size_t len = strlen(pass);
    memcpy(s_mock_ap_pass, pass, len + 1U);
    return true;
}

bool system_config_clear_softap_pass(void)
{
    s_mock_ap_pass[0] = '\0';
    return true;
}

uint8_t system_config_load_theme(uint8_t default_theme)
{
    return s_mock_ui_theme_set ? s_mock_ui_theme : default_theme;
}

bool system_config_save_theme(uint8_t theme_id)
{
    s_mock_ui_theme = theme_id;
    s_mock_ui_theme_set = true;
    return true;
}

uint32_t system_config_load_last_epoch(uint32_t default_epoch)
{
    return (s_mock_last_epoch >= SYS_CFG_MIN_VALID_EPOCH) ? s_mock_last_epoch : default_epoch;
}

bool system_config_save_last_epoch(uint32_t epoch_sec)
{
    if (epoch_sec < SYS_CFG_MIN_VALID_EPOCH) {
        return false;
    }
    if (s_mock_last_epoch >= epoch_sec || (epoch_sec - s_mock_last_epoch) < 60U) {
        return true;
    }
    s_mock_last_epoch = epoch_sec;
    return true;
}

int system_config_load_paired_hids(system_paired_hid_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    int n = (int)s_mock_hid_blob.count < max_items ? (int)s_mock_hid_blob.count : max_items;
    if (n > 0) {
        memcpy(out_list, s_mock_hid_blob.items, (size_t)n * sizeof(system_paired_hid_t));
    }
    return n;
}

bool system_config_upsert_paired_hid(const system_paired_hid_t *item)
{
    if (item == NULL || mac_is_zero(item->mac)) {
        return false;
    }
    blob_upsert(&s_mock_hid_blob, item);
    return true;
}

bool system_config_remove_paired_hid(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    return blob_remove(&s_mock_hid_blob, mac);
}

bool system_config_clear_paired_hids(void)
{
    memset(&s_mock_hid_blob, 0, sizeof(s_mock_hid_blob));
    return true;
}

int system_config_load_wifi_networks(system_wifi_network_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    int n = (int)s_mock_wifi_blob.count < max_items ? (int)s_mock_wifi_blob.count : max_items;
    if (n > 0) {
        memcpy(out_list, s_mock_wifi_blob.items, (size_t)n * sizeof(system_wifi_network_t));
    }
    return n;
}

bool system_config_upsert_wifi_network(const char *ssid, const char *password)
{
    return wifi_blob_upsert(&s_mock_wifi_blob, ssid, password);
}

bool system_config_remove_wifi_network(const char *ssid)
{
    return wifi_blob_remove(&s_mock_wifi_blob, ssid);
}

bool system_config_clear_wifi_networks(void)
{
    memset(&s_mock_wifi_blob, 0, sizeof(s_mock_wifi_blob));
    return true;
}
#endif
