#include "twitch_storage.h"

#include <string.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "nvs.h"
#include "esp_log.h"
static const char *TAG = "twitch_storage";
#endif

#define TWITCH_NVS_NS       "app_twitch"
#define TWITCH_NVS_KEY_LIST "channels"
#define TWITCH_NVS_KEY_FONT "font_sz"

twitch_font_size_t twitch_storage_sanitize_font_size(int val)
{
    if (val == (int)TWITCH_FONT_SMALL) return TWITCH_FONT_SMALL;
    if (val == (int)TWITCH_FONT_LARGE) return TWITCH_FONT_LARGE;
    return TWITCH_FONT_MEDIUM;
}

void twitch_storage_reset_defaults(twitch_channel_list_t *list)
{
    if (list == NULL) {
        return;
    }
    memset(list, 0, sizeof(*list));
    static const char *const k_defaults[3] = {"gaules", "alanzoka", "cellbit"};
    for (int i = 0; i < 3; i++) {
        memcpy(list->names[i], k_defaults[i], strlen(k_defaults[i]) + 1);
    }
    list->count = 3;
}

bool twitch_storage_add_channel(twitch_channel_list_t *list, const char *raw_name)
{
    if (list == NULL || raw_name == NULL || list->count >= TWITCH_MAX_CHANNELS) {
        return false;
    }
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (!twitch_sanitize_channel(raw_name, clean, sizeof(clean))) {
        return false;
    }
    for (uint8_t i = 0; i < list->count; i++) {
        if (strcmp(list->names[i], clean) == 0) {
            return false;
        }
    }
    memcpy(list->names[list->count], clean, strlen(clean) + 1);
    list->count++;
    return true;
}

bool twitch_storage_remove_channel(twitch_channel_list_t *list, const char *name)
{
    if (list == NULL || name == NULL || list->count == 0) {
        return false;
    }
    char clean[TWITCH_MAX_CHANNEL_LEN];
    if (!twitch_sanitize_channel(name, clean, sizeof(clean))) {
        return false;
    }
    for (uint8_t i = 0; i < list->count; i++) {
        if (strcmp(list->names[i], clean) == 0) {
            for (uint8_t j = i; j + 1 < list->count; j++) {
                memcpy(list->names[j], list->names[j + 1], TWITCH_MAX_CHANNEL_LEN);
            }
            list->count--;
            memset(list->names[list->count], 0, TWITCH_MAX_CHANNEL_LEN);
            return true;
        }
    }
    return false;
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

bool twitch_storage_load(twitch_channel_list_t *out_list)
{
    if (out_list == NULL) {
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(TWITCH_NVS_NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        twitch_storage_reset_defaults(out_list);
        return false;
    }
    size_t sz = sizeof(*out_list);
    twitch_channel_list_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    err = nvs_get_blob(handle, TWITCH_NVS_KEY_LIST, &tmp, &sz);
    nvs_close(handle);

    if (err != ESP_OK || sz != sizeof(tmp) || tmp.count > TWITCH_MAX_CHANNELS) {
        twitch_storage_reset_defaults(out_list);
        return false;
    }
    *out_list = tmp;
    return true;
}

bool twitch_storage_save(const twitch_channel_list_t *list)
{
    if (list == NULL || list->count > TWITCH_MAX_CHANNELS) {
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(TWITCH_NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, TWITCH_NVS_KEY_LIST, list, sizeof(*list));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving twitch channels: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

void twitch_storage_reset_for_test(void) {}

twitch_font_size_t twitch_storage_load_font_size(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(TWITCH_NVS_NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return TWITCH_FONT_MEDIUM;
    }
    uint8_t val = (uint8_t)TWITCH_FONT_MEDIUM;
    err = nvs_get_u8(handle, TWITCH_NVS_KEY_FONT, &val);
    nvs_close(handle);
    if (err != ESP_OK) {
        return TWITCH_FONT_MEDIUM;
    }
    return twitch_storage_sanitize_font_size((int)val);
}

bool twitch_storage_save_font_size(twitch_font_size_t sz)
{
    uint8_t val = (uint8_t)twitch_storage_sanitize_font_size((int)sz);
    nvs_handle_t handle;
    esp_err_t err = nvs_open(TWITCH_NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u8(handle, TWITCH_NVS_KEY_FONT, val);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed saving twitch font size: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

#else

static twitch_channel_list_t s_mock_list = {0};
static bool s_mock_saved = false;
static twitch_font_size_t s_mock_font_sz = TWITCH_FONT_MEDIUM;

bool twitch_storage_load(twitch_channel_list_t *out_list)
{
    if (out_list == NULL) {
        return false;
    }
    if (!s_mock_saved) {
        twitch_storage_reset_defaults(out_list);
        return false;
    }
    *out_list = s_mock_list;
    return true;
}

bool twitch_storage_save(const twitch_channel_list_t *list)
{
    if (list == NULL || list->count > TWITCH_MAX_CHANNELS) {
        return false;
    }
    s_mock_list = *list;
    s_mock_saved = true;
    return true;
}

void twitch_storage_reset_for_test(void)
{
    memset(&s_mock_list, 0, sizeof(s_mock_list));
    s_mock_saved = false;
    s_mock_font_sz = TWITCH_FONT_MEDIUM;
}

twitch_font_size_t twitch_storage_load_font_size(void)
{
    return s_mock_font_sz;
}

bool twitch_storage_save_font_size(twitch_font_size_t sz)
{
    s_mock_font_sz = twitch_storage_sanitize_font_size((int)sz);
    return true;
}

#endif
