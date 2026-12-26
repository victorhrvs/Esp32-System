#include <stdio.h>
#include "unity.h"
#include "nvs_flash.h"
#include "lvgl.h"
#include "esp_err.h"

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    if (!lv_is_initialized()) {
        lv_init();
    }
    if (lv_display_get_default() == NULL) {
        lv_display_create(320, 172);
    }

    printf("\n==== Running ESP32-S3 Modular System Unity Tests ====\n\n");
    UNITY_BEGIN();
    unity_run_all_tests();
    UNITY_END();

    printf("\n==== Interactive Unity menu (* runs all) ====\n\n");
    unity_run_menu();
}
