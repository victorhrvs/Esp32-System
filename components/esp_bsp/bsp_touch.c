#include "bsp_touch.h"
#include "bsp_pins.h"
#include "esp_lcd_touch_axs5106.h"
#include "esp_log.h"

static const char *TAG = "bsp_touch";

void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle,
                    i2c_master_bus_handle_t bus_handle,
                    uint16_t xmax,
                    uint16_t ymax,
                    uint16_t rotation)
{
    static i2c_master_dev_handle_t s_dev_handle = NULL;
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ESP_LCD_TOUCH_IO_I2C_AXS5106_ADDRESS,
        .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &s_dev_handle));

    esp_lcd_touch_config_t tp_cfg = {0};
    tp_cfg.x_max = (xmax < ymax) ? xmax : ymax;
    tp_cfg.y_max = (xmax < ymax) ? ymax : xmax;
    tp_cfg.rst_gpio_num = BSP_PIN_TP_RST;
    tp_cfg.int_gpio_num = BSP_PIN_TP_INT;

    if (rotation == 90) {
        tp_cfg.flags.swap_xy = 1;
        tp_cfg.flags.mirror_x = 0;
        tp_cfg.flags.mirror_y = 0;
    } else if (rotation == 180) {
        tp_cfg.flags.swap_xy = 0;
        tp_cfg.flags.mirror_x = 0;
        tp_cfg.flags.mirror_y = 1;
    } else if (rotation == 270) {
        tp_cfg.flags.swap_xy = 1;
        tp_cfg.flags.mirror_x = 1;
        tp_cfg.flags.mirror_y = 1;
    } else {
        tp_cfg.flags.swap_xy = 0;
        tp_cfg.flags.mirror_x = 1;
        tp_cfg.flags.mirror_y = 0;
    }

    esp_err_t err = esp_lcd_touch_new_i2c_axs5106(s_dev_handle, &tp_cfg, touch_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Touch init failed: %s", esp_err_to_name(err));
        *touch_handle = NULL;
    } else {
        ESP_LOGI(TAG, "AXS5106L touch initialized (rot=%u)", rotation);
    }
}
