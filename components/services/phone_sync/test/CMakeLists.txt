idf_component_register(
    SRCS "test_phone_sync.c"
    INCLUDE_DIRS "."
    REQUIRES unity phone_sync bluetooth storage_service wifi
)
