idf_component_register(
    SRCS "src/ble_service.c"
    INCLUDE_DIRS "include"
    REQUIRES bt nvs_flash esp_hid storage_service
)
