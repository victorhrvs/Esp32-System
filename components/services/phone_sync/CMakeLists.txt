idf_component_register(
    SRCS "src/phone_sync.c"
    INCLUDE_DIRS "include"
    REQUIRES storage_service bluetooth wifi esp_timer
)
