idf_component_register(
    SRCS
        "src/obd_storage.c"
        "src/efficiency_model.c"
        "src/obd_reader.c"
        "src/obd_logger.c"
        "src/obd_dash_screen.c"
        "src/obd_efficiency_screen.c"
        "src/obd_speed_screen.c"
        "src/obd_settings_screen.c"
        "src/app_obd2.c"
    INCLUDE_DIRS "include"
    REQUIRES core bluetooth wifi storage_service phone_sync ota_service esp_http_client esp-tls esp_timer mbedtls
    PRIV_REQUIRES nvs_flash espressif__esp_lvgl_port lvgl__lvgl
)
