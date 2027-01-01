idf_component_register(
    SRCS
        "src/storage_service.c"
        "src/system_config_storage.c"
        "src/sd_log_service.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_bsp nvs_flash esp_timer
)
