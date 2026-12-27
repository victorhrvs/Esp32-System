idf_component_register(
    SRCS
        "test_app_trackpad.c"
        "test_shell_ui_headless.c"
    INCLUDE_DIRS "."
    REQUIRES unity app_trackpad app_obd2 app_example core bluetooth wifi ota_service system_hal phone_sync storage_service lvgl__lvgl
)
