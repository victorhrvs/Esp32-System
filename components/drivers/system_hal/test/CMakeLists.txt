idf_component_register(
    SRCS "test_system_hal.c"
    INCLUDE_DIRS "."
    REQUIRES unity system_hal nvs_flash esp_driver_gpio
)
