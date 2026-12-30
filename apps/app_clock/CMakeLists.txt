idf_component_register(
    SRCS
        "src/clock_logic.c"
        "src/clock_storage.c"
        "src/app_clock.c"
    INCLUDE_DIRS "include"
    REQUIRES core storage_service wifi lvgl__lvgl
    PRIV_REQUIRES nvs_flash
)
