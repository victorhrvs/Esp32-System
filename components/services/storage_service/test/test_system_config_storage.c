#include "unity.h"
#include "system_config_storage.h"

TEST_CASE("system_config valida rotacao apenas 90 ou 270", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(90));
    TEST_ASSERT_TRUE(system_config_is_valid_rotation(270));
    TEST_ASSERT_FALSE(system_config_is_valid_rotation(0));
    TEST_ASSERT_FALSE(system_config_is_valid_rotation(180));
    TEST_ASSERT_FALSE(system_config_save_rotation(180));
}

TEST_CASE("system_config faz clamp de brilho entre 1 e 100", "[storage_service]")
{
    TEST_ASSERT_EQUAL_UINT8(1, system_config_clamp_brightness(0));
    TEST_ASSERT_EQUAL_UINT8(1, system_config_clamp_brightness(-50));
    TEST_ASSERT_EQUAL_UINT8(55, system_config_clamp_brightness(55));
    TEST_ASSERT_EQUAL_UINT8(100, system_config_clamp_brightness(150));
}

TEST_CASE("system_config persiste rotacao e brilho", "[storage_service]")
{
    TEST_ASSERT_TRUE(system_config_save_rotation(270));
    TEST_ASSERT_EQUAL_UINT16(270, system_config_load_rotation(90));
    TEST_ASSERT_TRUE(system_config_save_rotation(90));
    TEST_ASSERT_EQUAL_UINT16(90, system_config_load_rotation(270));

    TEST_ASSERT_TRUE(system_config_save_brightness(73));
    TEST_ASSERT_EQUAL_UINT8(73, system_config_load_brightness(50));
}
