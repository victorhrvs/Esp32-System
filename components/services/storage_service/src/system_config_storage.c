#include "system_config_storage.h"
#include "esp_log.h"

static const char *TAG = "sys_cfg_storage";

#define SYS_CFG_NAMESPACE      "sys_cfg"
#define SYS_CFG_KEY_ROTATION   "rotation"
#define SYS_CFG_KEY_BRIGHTNESS "brightness"

bool system_config_is_valid_rotation(uint16_t rotation)
{
    return (rotation == 90U || rotation == 270U);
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

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "nvs.h"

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
#else
static uint16_t s_mock_rot = 90U;
static uint8_t s_mock_bright = 60U;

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
#endif
