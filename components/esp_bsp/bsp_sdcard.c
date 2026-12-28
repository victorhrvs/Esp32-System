#include "bsp_sdcard.h"
#include "bsp_pins.h"

#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#if BSP_SDCARD_USE_SDSPI
#include "driver/sdspi_host.h"
#else
#include "driver/sdmmc_host.h"
#endif
#include "esp_log.h"

static const char *TAG = "bsp_sdcard";

static sdmmc_card_t *s_card = NULL;

static esp_err_t mount_sdcard(bool format_if_failed)
{
    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = format_if_failed,
        .max_files = 6,
        .allocation_unit_size = 16 * 1024,
    };

#if BSP_SDCARD_USE_SDSPI
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = BSP_LCD_SPI_HOST;

    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = BSP_PIN_SD_CS;
    slot_config.host_id = host.slot;

    return esp_vfs_fat_sdspi_mount(BSP_SDCARD_MOUNT_POINT, &host, &slot_config, &mount_config, &s_card);
#else
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = 4;
    slot_config.clk = BSP_PIN_SD_CLK;
    slot_config.cmd = BSP_PIN_SD_CMD;
    slot_config.d0 = BSP_PIN_SD_D0;
    slot_config.d1 = BSP_PIN_SD_D1;
    slot_config.d2 = BSP_PIN_SD_D2;
    slot_config.d3 = BSP_PIN_SD_D3;
    slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    return esp_vfs_fat_sdmmc_mount(BSP_SDCARD_MOUNT_POINT, &host, &slot_config, &mount_config, &s_card);
#endif
}

esp_err_t bsp_sdcard_init(void)
{
#if BSP_SDCARD_USE_SDSPI
    ESP_LOGI(TAG, "Mounting microSD via SDSPI (CS=%d) at %s", BSP_PIN_SD_CS, BSP_SDCARD_MOUNT_POINT);
#else
    ESP_LOGI(TAG, "Mounting microSD via SDMMC 4-bit at %s", BSP_SDCARD_MOUNT_POINT);
#endif
    esp_err_t ret = mount_sdcard(false);
    if (ret != ESP_OK) {
        s_card = NULL;
        ESP_LOGW(TAG, "SD card not mounted (%s)", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "SD card mounted (%llu MB)",
             (unsigned long long)(bsp_sdcard_get_size() / (1024ULL * 1024ULL)));
    return ESP_OK;
}

esp_err_t bsp_sdcard_format(void)
{
    if (s_card == NULL) {
        ESP_LOGI(TAG, "SD card not mounted; trying mount with format_if_mount_failed=true");
        esp_err_t ret = mount_sdcard(true);
        if (ret != ESP_OK) {
            s_card = NULL;
            ESP_LOGE(TAG, "Mount+format failed: %s", esp_err_to_name(ret));
        }
        return ret;
    }

    ESP_LOGI(TAG, "Formatting mounted SD card at %s", BSP_SDCARD_MOUNT_POINT);
    esp_err_t ret = esp_vfs_fat_sdcard_format(BSP_SDCARD_MOUNT_POINT, s_card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Format failed: %s", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "SD card formatted successfully");
    }
    return ret;
}

bool bsp_sdcard_is_mounted(void)
{
    return (s_card != NULL);
}

uint64_t bsp_sdcard_get_size(void)
{
    if (s_card == NULL) {
        return 0;
    }
    return ((uint64_t)s_card->csd.capacity) * ((uint64_t)s_card->csd.sector_size);
}

uint64_t bsp_sdcard_get_free_bytes(void)
{
    if (s_card == NULL) {
        return 0;
    }
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    if (esp_vfs_fat_info(BSP_SDCARD_MOUNT_POINT, &total_bytes, &free_bytes) == ESP_OK) {
        return free_bytes;
    }
    return 0;
}

const char *bsp_sdcard_get_mount_point(void)
{
    return BSP_SDCARD_MOUNT_POINT;
}
