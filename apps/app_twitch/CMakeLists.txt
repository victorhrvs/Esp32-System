idf_component_register(
    SRCS
        "src/twitch_irc.c"
        "src/twitch_storage.c"
        "src/twitch_client.c"
        "src/twitch_screens.c"
        "src/app_twitch.c"
    INCLUDE_DIRS "include"
    REQUIRES core wifi storage_service esp_http_client esp-tls mbedtls esp_timer
    PRIV_REQUIRES nvs_flash espressif__esp_lvgl_port lvgl__lvgl lwip
)
