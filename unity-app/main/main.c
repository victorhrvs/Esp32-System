#include <stdio.h>
#include "unity.h"
#include "nvs_flash.h"
#include "lvgl.h"
#include "esp_err.h"
#include "esp_timer.h"

static uint16_t s_lv_draw_buf[320 * 16];

static uint32_t unity_lv_tick_cb(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void unity_lv_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)area;
    (void)px_map;
    lv_display_flush_ready(disp);
}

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
        lv_tick_set_cb(unity_lv_tick_cb);
    }
    if (lv_display_get_default() == NULL) {
        lv_display_t *disp = lv_display_create(320, 172);
        lv_display_set_flush_cb(disp, unity_lv_flush_cb);
        lv_display_set_buffers(disp, s_lv_draw_buf, NULL,
                               sizeof(s_lv_draw_buf),
                               LV_DISPLAY_RENDER_MODE_PARTIAL);
    }

    printf("\n==== Interactive Unity menu (* runs all) ====\n\n");
    unity_run_menu();
}
