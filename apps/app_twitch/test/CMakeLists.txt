idf_component_register(
    SRCS
        "test_app_twitch.c"
    INCLUDE_DIRS "."
    REQUIRES unity app_twitch core wifi storage_service
)
