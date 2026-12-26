idf_component_register(
    SRCS "src/ota_service.c"
    INCLUDE_DIRS "include"
    REQUIRES wifi system_hal nvs_flash app_update esp_http_server esp_timer
)
