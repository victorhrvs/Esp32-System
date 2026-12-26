idf_component_register(
    SRCS
        "src/app_manager.c"
        "src/screen_power.c"
        "src/ui_flex_list.c"
        "src/shell_ui.c"
        "src/launcher_screen.c"
        "src/system_info_screen.c"
        "src/settings_screen.c"
        "src/ble_scan_screen.c"
    INCLUDE_DIRS "include"
    REQUIRES lvgl__lvgl system_hal storage_service bluetooth wifi
    PRIV_REQUIRES espressif__esp_lvgl_port
)
