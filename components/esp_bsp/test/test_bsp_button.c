#include <stdint.h>
#include "unity.h"
#include "bsp_button.h"

TEST_CASE("bsp_button debounce rejeita ruido <40ms, dispara 1x na soltura e trata wraparound", "[esp_bsp]")
{
    bsp_button_reset_for_test();

    /* Ruido curto (<40ms) pressionando e soltando nao dispara */
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, 100));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, 139));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 139));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 200));

    /* Pressao valida >= 40ms e soltura valida >= 40ms dispara exatamente 1 vez */
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, 300));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, 339));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, 340)); /* estabilizou pressionado */
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 400));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 439));
    TEST_ASSERT_TRUE(bsp_button_debounce_step(false, 440));  /* dispara na soltura estavel */
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 441)); /* nao repete */
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, 600));

    /* Wraparound uint32_t */
    uint32_t t0 = 0xFFFFFFF0U;
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, t0));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(true, t0 + 40U));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, t0 + 80U));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, t0 + 119U));
    TEST_ASSERT_TRUE(bsp_button_debounce_step(false, t0 + 120U));
    TEST_ASSERT_FALSE(bsp_button_debounce_step(false, t0 + 160U));

    bsp_button_reset_for_test();
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
TEST_CASE("bsp_button inicializa GPIO0 real sem disparo em repouso", "[esp_bsp][hw]")
{
    bsp_button_reset_for_test();
    bsp_button_init();

    TEST_ASSERT_FALSE(bsp_button_poll_home_short_press(0));
    TEST_ASSERT_FALSE(bsp_button_poll_home_short_press(50));
    TEST_ASSERT_FALSE(bsp_button_poll_home_short_press(100));

    bsp_button_reset_for_test();
}
#endif
