idf_component_register(
    SRCS
        "test_ota_service.c"
    INCLUDE_DIRS "."
    REQUIRES unity ota_service wifi system_hal esp_http_client esp_timer
)
