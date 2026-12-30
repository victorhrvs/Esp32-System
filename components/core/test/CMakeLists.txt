idf_component_register(
    SRCS
        "test_app_manager.c"
        "test_shell_swipe.c"
        "test_screen_power.c"
        "test_auto_rotate.c"
        "test_hid_input.c"
        "test_ui_fonts.c"
        "test_ui_keyboard.c"
        "test_ui_theme.c"
    INCLUDE_DIRS "."
    REQUIRES unity core
)
