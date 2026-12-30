set(MAIN_PRIV_REQUIRES
    nvs_flash
    app_update
    esp_timer
    esp_bsp
    system_hal
    storage_service
    bluetooth
    wifi
    phone_sync
    ota_service
    core
    app_clock
    app_obd2
    app_trackpad
    app_twitch
    app_youtube
    supermini_bench
    esp_lcd_touch_axs5106
    espressif__esp_lvgl_port
    espressif__esp_lcd_touch
    lvgl__lvgl
)

idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES ${MAIN_PRIV_REQUIRES}
)
