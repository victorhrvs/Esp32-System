idf_component_register(
    SRCS
        "src/ota_service.c"
        "src/ota_github.c"
    INCLUDE_DIRS "include"
    REQUIRES wifi system_hal storage_service phone_sync nvs_flash app_update esp_http_server esp_timer esp_http_client esp-tls mbedtls
)
