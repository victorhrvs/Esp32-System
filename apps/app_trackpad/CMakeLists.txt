idf_component_register(
    SRCS
        "src/trackpad_storage.c"
        "src/trackpad_engine.c"
        "src/trackpad_screen.c"
        "src/trackpad_settings_screen.c"
        "src/app_trackpad.c"
    INCLUDE_DIRS "include"
    REQUIRES core bluetooth storage_service
    PRIV_REQUIRES nvs_flash esp_hw_support lvgl__lvgl
)
