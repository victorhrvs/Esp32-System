#include "unity.h"
#include "screen_power.h"

TEST_CASE("screen_power apaga por inatividade e respeita keep_screen_on", "[core]")
{
    TEST_ASSERT_TRUE(screen_power_evaluate(10000, 0, 30000, false, true));
    TEST_ASSERT_FALSE(screen_power_evaluate(30000, 0, 30000, false, true));
    TEST_ASSERT_TRUE(screen_power_evaluate(90000, 0, 30000, true, false));
}

TEST_CASE("screen_power lida com wraparound de uint32_t", "[core]")
{
    uint32_t last = 0xFFFFF000U;
    uint32_t now_before = last + 10000U;
    uint32_t now_after = last + 35000U;
    TEST_ASSERT_TRUE(screen_power_evaluate(now_before, last, 30000U, false, true));
    TEST_ASSERT_FALSE(screen_power_evaluate(now_after, last, 30000U, false, true));
}

TEST_CASE("screen_power nao apaga se last_activity_ms for mais recente que now_ms", "[core]")
{
    /* Regressao do bug visto no ESP32-C6: t=4435, s_last_activity_ms=4437 */
    TEST_ASSERT_TRUE(screen_power_evaluate(4435U, 4437U, 30000U, false, true));
    TEST_ASSERT_TRUE(screen_power_evaluate(0xFFFFFFFEU, 0x00000005U, 30000U, false, true));
}
