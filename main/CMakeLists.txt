idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        nvs_flash
        app_update
        esp_timer
        esp_bsp
        system_hal
        storage_service
        bluetooth
        wifi
        ota_service
        core
        app_example
        espressif__esp_lvgl_port
        espressif__esp_lcd_touch
        lvgl__lvgl
)
