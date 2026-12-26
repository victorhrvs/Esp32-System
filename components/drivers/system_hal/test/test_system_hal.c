#include <string.h>
#include "unity.h"
#include "system_hal.h"

static bool mock_provider(system_hal_info_t *out)
{
    snprintf(out->chip_name, sizeof(out->chip_name), "Mock-S3");
    out->cpu_freq_mhz = 240;
    out->has_temp = true;
    out->chip_temp_c = 41.5f;
    out->psram_total_bytes = 8U * 1024U * 1024U;
    out->psram_free_bytes = 7U * 1024U * 1024U;
    return true;
}

TEST_CASE("system_hal rejeita ponteiro NULL", "[system_hal]")
{
    TEST_ASSERT_FALSE(system_hal_get_info(NULL));
}

TEST_CASE("system_hal suporta injecao de provider mock", "[system_hal]")
{
    system_hal_set_provider(mock_provider);
    system_hal_info_t info;
    TEST_ASSERT_TRUE(system_hal_get_info(&info));
    TEST_ASSERT_EQUAL_STRING("Mock-S3", info.chip_name);
    TEST_ASSERT_EQUAL_UINT32(240, info.cpu_freq_mhz);
    TEST_ASSERT_TRUE(info.has_temp);
    system_hal_set_provider(NULL);
}
