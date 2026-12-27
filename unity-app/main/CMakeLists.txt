idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES unity nvs_flash lvgl__lvgl esp_timer
)
