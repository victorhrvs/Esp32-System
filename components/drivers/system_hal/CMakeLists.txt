idf_component_register(
    SRCS "src/system_hal.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_bsp esp_driver_tsens esp_app_format esp_partition esp_hw_support app_update esp_driver_usb_serial_jtag
)
