#include <stdint.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"
#include "esp_lvgl_port.h"

#include "bsp_pins.h"
#include "bsp_spi.h"
#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_touch.h"
#include "bsp_battery.h"
#include "bsp_button.h"

#include "system_hal.h"
#include "storage_service.h"
#include "system_config_storage.h"
#include "app_manager.h"
#include "shell_ui.h"
#include "screen_power.h"
#include "app_example.h"

static const char *TAG = "main";

static esp_lcd_panel_io_handle_t s_io_handle = NULL;
static esp_lcd_panel_handle_t s_panel_handle = NULL;
static esp_lcd_touch_handle_t s_touch_handle = NULL;
static lv_display_t *s_disp = NULL;

static uint16_t s_boot_rotation = 90U;
static uint16_t s_current_rotation = 90U;
static uint8_t s_brightness = 60U;

static volatile uint32_t s_last_activity_ms = 0;
static volatile bool s_screen_on = true;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void on_user_activity(void)
{
    s_last_activity_ms = now_ms();
    if (!s_screen_on) {
        s_screen_on = true;
        bsp_display_set_brightness(s_brightness);
    }
}

static uint16_t cb_get_rotation(void)
{
    return s_current_rotation;
}

static uint16_t cb_toggle_rotation(void)
{
    uint16_t next = (s_current_rotation == 90U) ? 270U : 90U;
    s_current_rotation = next;
    (void)system_config_save_rotation(next);

    if (s_disp != NULL) {
        /* Em LVGL 9, apenas lv_display_set_rotation() ajusta display + touch corretamente */
        lv_display_rotation_t rel = (next == s_boot_rotation)
                                        ? LV_DISPLAY_ROTATION_0
                                        : LV_DISPLAY_ROTATION_180;
        lv_display_set_rotation(s_disp, rel);
    }
    on_user_activity();
    return s_current_rotation;
}

static uint8_t cb_get_brightness(void)
{
    return s_brightness;
}

static void cb_set_brightness(uint8_t brightness)
{
    s_brightness = system_config_clamp_brightness(brightness);
    (void)system_config_save_brightness(s_brightness);
    if (s_screen_on) {
        bsp_display_set_brightness(s_brightness);
    }
    on_user_activity();
}

static void screen_power_task(void *arg)
{
    (void)arg;
    (void)esp_task_wdt_add(NULL);

    while (true) {
        uint32_t t = now_ms();

        if (bsp_button_poll_home_short_press(t)) {
            ESP_LOGI(TAG, "BOOT/Home short press -> Launcher");
            on_user_activity();
            if (lvgl_port_lock(100)) {
                shell_ui_handle_home_button();
                lvgl_port_unlock();
            }
        }

        if (lvgl_port_lock(50)) {
            app_manager_poll_triggers();
            lvgl_port_unlock();
        }

        bool keep_on = app_manager_wants_keep_screen_on();
        bool desired = screen_power_evaluate(t,
                                             s_last_activity_ms,
                                             SCREEN_POWER_DEFAULT_TIMEOUT_MS,
                                             keep_on,
                                             s_screen_on);
        if (desired != s_screen_on) {
            s_screen_on = desired;
            bsp_display_set_brightness(desired ? s_brightness : 0U);
            ESP_LOGI(TAG, "Backlight -> %s", desired ? "ON" : "OFF");
        }

        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Booting Waveshare ESP32-S3-Touch-LCD-1.47 Modular System");

    /* Marca firmware como válido (rollback OTA seguro) */
    (void)esp_ota_mark_app_valid_cancel_rollback();

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_boot_rotation = system_config_load_rotation(90U);
    s_current_rotation = s_boot_rotation;
    s_brightness = system_config_load_brightness(60U);

    bsp_spi_init();
    i2c_master_bus_handle_t i2c_bus = bsp_i2c_init();
    bsp_display_init(&s_io_handle, &s_panel_handle, BSP_LCD_V_RES * BSP_LCD_H_RES * 2);
    bsp_display_brightness_init();
    bsp_display_set_brightness(s_brightness);
    bsp_touch_init(&s_touch_handle, i2c_bus, BSP_LCD_H_RES, BSP_LCD_V_RES, s_boot_rotation);
    (void)storage_service_sdcard_init();
    bsp_battery_init();
    bsp_button_init();
    system_hal_init();

    const lvgl_port_cfg_t lvgl_cfg = {
        .task_priority = 4,
        .task_stack = 8192,
        .task_affinity = -1,
        .task_max_sleep_ms = 5,
        .timer_period_ms = 1,
    };
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_io_handle,
        .panel_handle = s_panel_handle,
        .buffer_size = BSP_LCD_V_RES * 43,
        .double_buffer = true,
        .hres = BSP_LCD_V_RES,
        .vres = BSP_LCD_H_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565_SWAPPED,
        .rotation = {
            .swap_xy = true,
            .mirror_x = (s_boot_rotation == 270U),
            .mirror_y = (s_boot_rotation == 90U),
        },
        .flags = {
            .buff_dma = true,
            .swap_bytes = false,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_X, BSP_LCD_GAP_Y));

    if (s_touch_handle != NULL) {
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = s_disp,
            .handle = s_touch_handle,
        };
        (void)lvgl_port_add_touch(&touch_cfg);
    }

    s_last_activity_ms = now_ms();

    if (lvgl_port_lock(1000)) {
        shell_ui_config_t ui_cfg = {
            .get_rotation = cb_get_rotation,
            .on_toggle_rotation = cb_toggle_rotation,
            .get_brightness = cb_get_brightness,
            .on_set_brightness = cb_set_brightness,
            .on_user_activity = on_user_activity,
        };
        shell_ui_init(&ui_cfg);

        /* Registra aplicativos disponíveis (nenhum é iniciado no boot) */
        (void)app_manager_register(app_example_get_desc());
        shell_ui_refresh_launcher();
        lvgl_port_unlock();
    }

    if (xTaskCreate(screen_power_task, "screen_power", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create screen_power task");
    }
}
