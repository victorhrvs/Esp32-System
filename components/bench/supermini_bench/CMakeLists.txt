idf_component_register(
    SRCS
        "src/supermini_bench_proto.c"
        "src/supermini_bench.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash app_update esp_timer esp_bsp system_hal ota_service phone_sync bluetooth wifi
)
