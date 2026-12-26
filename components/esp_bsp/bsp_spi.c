#include "bsp_spi.h"
#include "bsp_pins.h"
#include "esp_log.h"

static const char *TAG = "bsp_spi";

void bsp_spi_init(void)
{
    ESP_LOGI(TAG, "Initializing SPI2 bus for LCD (SCLK=%d MOSI=%d)", BSP_PIN_LCD_SCL, BSP_PIN_LCD_MOSI);

    spi_bus_config_t buscfg = {
        .sclk_io_num = BSP_PIN_LCD_SCL,
        .mosi_io_num = BSP_PIN_LCD_MOSI,
        .miso_io_num = BSP_PIN_LCD_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BSP_LCD_V_RES * BSP_LCD_H_RES * 2,
    };

    ESP_ERROR_CHECK(spi_bus_initialize(BSP_LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
}
