#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_log.h"

static const char *TAG = "bsp_i2c";

i2c_master_bus_handle_t bsp_i2c_init(void)
{
    ESP_LOGI(TAG, "Initializing I2C0 bus for touch (SCL=%d SDA=%d)", BSP_PIN_I2C_SCL, BSP_PIN_I2C_SDA);

    i2c_master_bus_handle_t bus_handle = NULL;
    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = BSP_I2C_PORT_NUM,
        .scl_io_num = BSP_PIN_I2C_SCL,
        .sda_io_num = BSP_PIN_I2C_SDA,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = 1,
        },
    };

    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));
    return bus_handle;
}
