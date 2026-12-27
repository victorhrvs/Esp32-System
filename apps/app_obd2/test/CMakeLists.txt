idf_component_register(
    SRCS "test_app_obd2.c"
    INCLUDE_DIRS "."
    REQUIRES unity app_obd2 core phone_sync bluetooth wifi storage_service fatfs wear_levelling
)
