#include "bsp_display.h"
#include "bsp_pins.h"

#include "driver/ledc.h"
#include "esp_lcd_jd9853.h"
#include "esp_log.h"

static const char *TAG = "bsp_display";

#define LCD_BL_LEDC_TIMER     LEDC_TIMER_0
#define LCD_BL_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define LCD_BL_LEDC_CHANNEL   LEDC_CHANNEL_0
#define LCD_BL_LEDC_DUTY_RES  LEDC_TIMER_10_BIT
#define LCD_BL_LEDC_DUTY_MAX  (1024U)
#define LCD_BL_LEDC_FREQ_HZ   (5000U)

static uint8_t s_brightness = 0;

void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle,
                      esp_lcd_panel_handle_t *panel_handle,
                      size_t max_transfer_sz)
{
    (void)max_transfer_sz;
    ESP_LOGI(TAG, "Installing JD9853 panel IO (CS=%d DC=%d RST=%d)",
             BSP_PIN_LCD_CS, BSP_PIN_LCD_DC, BSP_PIN_LCD_RST);

    esp_lcd_panel_io_spi_config_t io_config =
        JD9853_PANEL_IO_SPI_CONFIG(BSP_PIN_LCD_CS, BSP_PIN_LCD_DC, NULL, NULL);
    io_config.pclk_hz = BSP_LCD_PIXEL_CLOCK_HZ;

    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BSP_LCD_SPI_HOST,
                                             &io_config, io_handle));

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = BSP_PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };

    ESP_ERROR_CHECK(esp_lcd_new_panel_jd9853(*io_handle, &panel_config, panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(*panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(*panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(*panel_handle, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(*panel_handle, false, false));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(*panel_handle, true));
}

void bsp_display_brightness_init(void)
{
    ledc_timer_config_t ledc_timer = {
        .speed_mode = LCD_BL_LEDC_MODE,
        .timer_num = LCD_BL_LEDC_TIMER,
        .duty_resolution = LCD_BL_LEDC_DUTY_RES,
        .freq_hz = LCD_BL_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&ledc_timer));

    ledc_channel_config_t ledc_channel = {
        .speed_mode = LCD_BL_LEDC_MODE,
        .channel = LCD_BL_LEDC_CHANNEL,
        .timer_sel = LCD_BL_LEDC_TIMER,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = BSP_PIN_LCD_BL,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ledc_channel));
}

void bsp_display_set_brightness(uint8_t brightness)
{
    if (brightness > 100) {
        brightness = 100;
    }

    s_brightness = brightness;
    uint32_t duty = ((uint32_t)brightness * (LCD_BL_LEDC_DUTY_MAX - 1U)) / 100U;

    esp_err_t err = ledc_set_duty(LCD_BL_LEDC_MODE, LCD_BL_LEDC_CHANNEL, duty);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ledc_set_duty failed: %s", esp_err_to_name(err));
        return;
    }
    err = ledc_update_duty(LCD_BL_LEDC_MODE, LCD_BL_LEDC_CHANNEL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ledc_update_duty failed: %s", esp_err_to_name(err));
        return;
    }
}

uint8_t bsp_display_get_brightness(void)
{
    return s_brightness;
}
