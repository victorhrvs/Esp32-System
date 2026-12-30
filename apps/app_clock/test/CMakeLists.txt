idf_component_register(
    SRCS "test_app_clock.c"
    INCLUDE_DIRS "."
    REQUIRES unity app_clock core wifi storage_service
)
