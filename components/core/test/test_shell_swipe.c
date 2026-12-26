#include "unity.h"
#include "shell_ui.h"

TEST_CASE("shell_evaluate_swipe detecta esquerda, direita e descarta pequenos/verticais", "[core]")
{
    TEST_ASSERT_EQUAL(SHELL_SWIPE_LEFT, shell_evaluate_swipe(200, 80, 120, 85));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_RIGHT, shell_evaluate_swipe(80, 80, 170, 90));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_evaluate_swipe(100, 80, 120, 80));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_evaluate_swipe(100, 20, 150, 150));
}
