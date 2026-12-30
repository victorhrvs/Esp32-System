idf_component_register(
    SRCS
        "src/youtube_proto.c"
        "src/youtube_storage.c"
        "src/youtube_client.c"
        "src/youtube_screens.c"
        "src/app_youtube.c"
    INCLUDE_DIRS "include"
    REQUIRES core wifi storage_service esp_http_client esp-tls mbedtls esp_timer
    PRIV_REQUIRES nvs_flash espressif__esp_lvgl_port lvgl__lvgl
)
