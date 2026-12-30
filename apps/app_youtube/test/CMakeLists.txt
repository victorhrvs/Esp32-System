idf_component_register(
    SRCS
        "test_app_youtube.c"
    INCLUDE_DIRS "."
    REQUIRES unity app_youtube core wifi storage_service
)
