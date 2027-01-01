idf_component_register(
    SRCS
        "test_system_config_storage.c"
        "test_sd_log_service.c"
    INCLUDE_DIRS "."
    REQUIRES unity storage_service
)
