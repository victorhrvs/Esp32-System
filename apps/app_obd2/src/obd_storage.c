#include "obd_storage.h"
#include "obd2_config_loader.h"

#include <math.h>
#include <string.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "obd_storage";
#endif

#define OBD_NVS_NS       "obd2_cfg"
#define OBD_NVS_KEY_MAC  "mac"
#define OBD_NVS_KEY_VOFF "v_offset_mv"

float obd_storage_clamp_voltage_offset(float offset_v)
{
    if (!isfinite(offset_v)) {
        return 0.0f;
    }
    if (offset_v < -5.0f) {
        return -5.0f;
    }
    if (offset_v > 5.0f) {
        return 5.0f;
    }
    return offset_v;
}

static void get_default_mac(uint8_t out_mac[6])
{
    static const uint8_t k_def[6] = OBD2_DEFAULT_MAC;
    memcpy(out_mac, k_def, 6);
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)

float obd_storage_load_voltage_offset(void)
{
    nvs_handle_t h;
    if (nvs_open(OBD_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return obd_storage_clamp_voltage_offset(OBD2_VOLTAGE_OFFSET_V);
    }
    int32_t mv = 0;
    esp_err_t err = nvs_get_i32(h, OBD_NVS_KEY_VOFF, &mv);
    nvs_close(h);
    if (err != ESP_OK) {
        return obd_storage_clamp_voltage_offset(OBD2_VOLTAGE_OFFSET_V);
    }
    return obd_storage_clamp_voltage_offset((float)mv / 1000.0f);
}

bool obd_storage_save_voltage_offset(float offset_v)
{
    float clamped = obd_storage_clamp_voltage_offset(offset_v);
    int32_t mv = (int32_t)lroundf(clamped * 1000.0f);
    nvs_handle_t h;
    esp_err_t err = nvs_open(OBD_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_i32(h, OBD_NVS_KEY_VOFF, mv);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
}

void obd_storage_load_mac(uint8_t out_mac[6])
{
    if (out_mac == NULL) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(OBD_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        get_default_mac(out_mac);
        return;
    }
    size_t len = 6;
    esp_err_t err = nvs_get_blob(h, OBD_NVS_KEY_MAC, out_mac, &len);
    nvs_close(h);
    if (err != ESP_OK || len != 6) {
        get_default_mac(out_mac);
    }
}

bool obd_storage_save_mac(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(OBD_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(h, OBD_NVS_KEY_MAC, mac, 6);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
}

bool obd_storage_reset_mac_default(void)
{
    uint8_t def[6];
    get_default_mac(def);
    return obd_storage_save_mac(def);
}

void obd_storage_reset_for_test(void) {}

#else

static bool s_mock_voff_set = false;
static float s_mock_voff = 0.0f;
static bool s_mock_mac_set = false;
static uint8_t s_mock_mac[6] = {0};

float obd_storage_load_voltage_offset(void)
{
    return s_mock_voff_set ? s_mock_voff : obd_storage_clamp_voltage_offset(OBD2_VOLTAGE_OFFSET_V);
}

bool obd_storage_save_voltage_offset(float offset_v)
{
    s_mock_voff = obd_storage_clamp_voltage_offset(offset_v);
    s_mock_voff_set = true;
    return true;
}

void obd_storage_load_mac(uint8_t out_mac[6])
{
    if (out_mac == NULL) {
        return;
    }
    if (s_mock_mac_set) {
        memcpy(out_mac, s_mock_mac, 6);
    } else {
        get_default_mac(out_mac);
    }
}

bool obd_storage_save_mac(const uint8_t mac[6])
{
    if (mac == NULL) {
        return false;
    }
    memcpy(s_mock_mac, mac, 6);
    s_mock_mac_set = true;
    return true;
}

bool obd_storage_reset_mac_default(void)
{
    uint8_t def[6];
    get_default_mac(def);
    return obd_storage_save_mac(def);
}

void obd_storage_reset_for_test(void)
{
    s_mock_voff_set = false;
    s_mock_voff = 0.0f;
    s_mock_mac_set = false;
    memset(s_mock_mac, 0, sizeof(s_mock_mac));
}

#endif
