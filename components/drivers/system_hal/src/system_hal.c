#include "system_hal.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static const char *TAG = "system_hal";
#endif
static system_hal_provider_fn_t s_custom_provider = NULL;

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_chip_info.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_image_format.h"
#include "driver/temperature_sensor.h"
#include "esp_private/esp_clk.h"
#include "bsp_sdcard.h"
#include "bsp_battery.h"
#include "soc/soc_caps.h"
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include "driver/usb_serial_jtag.h"
#endif

static temperature_sensor_handle_t s_temp_handle = NULL;
static bool s_flash_cached = false;
static uint32_t s_flash_free_bytes = 0;
static uint32_t s_flash_total_bytes = 0;

static void cache_flash_usage(void)
{
    if (s_flash_cached) {
        return;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != NULL) {
        s_flash_total_bytes = running->size;
        esp_partition_pos_t pos = {
            .offset = running->address,
            .size = running->size,
        };
        esp_image_metadata_t meta;
        memset(&meta, 0, sizeof(meta));
        if (esp_image_get_metadata(&pos, &meta) == ESP_OK && meta.image_len <= running->size) {
            s_flash_free_bytes = running->size - meta.image_len;
        }
    }
    s_flash_cached = true;
}

void system_hal_init(void)
{
    if (s_temp_handle == NULL) {
        temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(10, 80);
        esp_err_t err = temperature_sensor_install(&cfg, &s_temp_handle);
        if (err == ESP_OK) {
            err = temperature_sensor_enable(s_temp_handle);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Failed to enable temp sensor: %s", esp_err_to_name(err));
                temperature_sensor_uninstall(s_temp_handle);
                s_temp_handle = NULL;
            }
        } else {
            ESP_LOGW(TAG, "Temp sensor unavailable: %s", esp_err_to_name(err));
            s_temp_handle = NULL;
        }
    }
    cache_flash_usage();
}

void system_hal_deinit(void)
{
    if (s_temp_handle != NULL) {
        temperature_sensor_disable(s_temp_handle);
        temperature_sensor_uninstall(s_temp_handle);
        s_temp_handle = NULL;
    }
}

bool system_hal_get_info(system_hal_info_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    if (s_custom_provider != NULL) {
        return s_custom_provider(out);
    }

    cache_flash_usage();

    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    const char *model_str = "ESP32";
    switch (chip_info.model) {
        case CHIP_ESP32S3: model_str = "ESP32-S3"; break;
        case CHIP_ESP32C6: model_str = "ESP32-C6"; break;
        default: break;
    }
    snprintf(out->chip_name, sizeof(out->chip_name), "%s (%d %s)",
             model_str, chip_info.cores, (chip_info.cores == 1) ? "core" : "cores");
    out->cpu_freq_mhz = (uint32_t)(esp_clk_cpu_freq() / 1000000);

    if (s_temp_handle != NULL) {
        float t = 0.0f;
        if (temperature_sensor_get_celsius(s_temp_handle, &t) == ESP_OK) {
            out->chip_temp_c = t;
            out->has_temp = true;
        }
    }

    out->ram_free_bytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    out->ram_total_bytes = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    out->psram_free_bytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    out->psram_total_bytes = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    out->flash_free_bytes = s_flash_free_bytes;
    out->flash_total_bytes = s_flash_total_bytes;

    out->sd_mounted = bsp_sdcard_is_mounted();
    if (out->sd_mounted) {
        out->sd_total_bytes = bsp_sdcard_get_size();
        out->sd_free_bytes = bsp_sdcard_get_free_bytes();
    }

    float vbat = 0.0f;
    if (bsp_battery_get_voltage(&vbat, NULL)) {
        out->battery_voltage_v = vbat;
        out->has_battery = true;
    }

    bool usb_conn = false;
#if SOC_USB_SERIAL_JTAG_SUPPORTED
    usb_conn = usb_serial_jtag_is_connected();
#endif
    out->battery_charging = system_hal_eval_battery_charging(vbat, out->has_battery, usb_conn);
    snprintf(out->reset_reason_str, sizeof(out->reset_reason_str), "%s",
             system_hal_reset_reason_to_str((int)esp_reset_reason()));

    return true;
}
#else
void system_hal_init(void) {}
void system_hal_deinit(void) {}

bool system_hal_get_info(system_hal_info_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (s_custom_provider != NULL) {
        return s_custom_provider(out);
    }
    snprintf(out->chip_name, sizeof(out->chip_name), "ESP32-S3 (Mock)");
    out->cpu_freq_mhz = 240;
    snprintf(out->reset_reason_str, sizeof(out->reset_reason_str), "POWERON");
    return true;
}
#endif

const char *system_hal_reset_reason_to_str(int reason)
{
    /* Valores estaveis de esp_reset_reason_t (ESP-IDF) */
    switch (reason) {
        case 1:  return "POWERON";
        case 2:  return "EXT";
        case 3:  return "SW";
        case 4:  return "PANIC";
        case 5:  return "INT_WDT";
        case 6:  return "TASK_WDT";
        case 7:  return "WDT";
        case 8:  return "DEEPSLEEP";
        case 9:  return "BROWNOUT";
        case 10: return "SDIO";
        case 11: return "USB";
        case 12: return "JTAG";
        case 13: return "EFUSE";
        case 14: return "PWR_GLITCH";
        case 15: return "CPU_LOCKUP";
        default: return "UNKNOWN";
    }
}

bool system_hal_eval_battery_charging(float vbat_v, bool has_battery, bool usb_connected)
{
    if (!has_battery) {
        return false;
    }
    return usb_connected || (vbat_v >= SYSTEM_HAL_CHARGING_VBAT_THRESHOLD_V);
}

void system_hal_set_provider(system_hal_provider_fn_t provider)
{
    s_custom_provider = provider;
}
