idf_component_register(
    SRCS
        "src/storage_service.c"
        "src/system_config_storage.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_bsp nvs_flash
)
