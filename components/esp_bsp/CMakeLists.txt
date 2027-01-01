if(NOT IDF_TARGET STREQUAL "linux")
set(BSP_SD_REQUIRES esp_driver_sdmmc)
if(IDF_TARGET STREQUAL "esp32c6")
    set(BSP_SD_REQUIRES esp_driver_sdspi)
endif()

idf_component_register(
    SRCS
        "bsp_spi.c"
        "bsp_i2c.c"
        "bsp_display.c"
        "bsp_touch.c"
        "bsp_sdcard.c"
        "bsp_battery.c"
        "bsp_button.c"
        "bsp_qmi8658.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_driver_gpio
        esp_driver_spi
        esp_driver_i2c
        esp_driver_ledc
        ${BSP_SD_REQUIRES}
        esp_adc
        esp_timer
        esp_lcd
        fatfs
        sdmmc
        esp_lcd_jd9853
        esp_lcd_touch_axs5106
        espressif__esp_lcd_touch
)
endif()
