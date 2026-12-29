idf_component_register(
    SRCS
        "src/app_manager.c"
        "src/screen_power.c"
        "src/auto_rotate.c"
        "src/hid_input.c"
        "src/ui_fonts.c"
        "src/fonts/ui_font_latin1_10.c"
        "src/fonts/ui_font_latin1_12.c"
        "src/fonts/ui_font_latin1_14.c"
        "src/fonts/ui_font_latin1_16.c"
        "src/ui_flex_list.c"
        "src/ui_keyboard.c"
        "src/ui_status_bar.c"
        "src/shell_ui.c"
        "src/launcher_screen.c"
        "src/system_info_screen.c"
        "src/settings_screen.c"
        "src/bt_config_screen.c"
        "src/rotation_screen.c"
        "src/advanced_settings_screen.c"
        "src/wifi_config_screen.c"
        "src/ble_scan_screen.c"
        "src/ota_screen.c"
        "src/wifi_log_screen.c"
    INCLUDE_DIRS "include"
    REQUIRES lvgl__lvgl system_hal storage_service bluetooth wifi ota_service phone_sync
    PRIV_REQUIRES espressif__esp_lvgl_port
)
