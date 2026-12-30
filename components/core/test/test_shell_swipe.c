#include "unity.h"
#include "shell_ui.h"

TEST_CASE("shell_evaluate_swipe detecta esquerda, direita e descarta pequenos/verticais", "[core]")
{
    TEST_ASSERT_EQUAL(SHELL_SWIPE_LEFT, shell_evaluate_swipe(200, 80, 120, 85));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_RIGHT, shell_evaluate_swipe(80, 80, 170, 90));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_evaluate_swipe(100, 80, 120, 80));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_evaluate_swipe(100, 20, 150, 150));
    /* Fronteira exata de SHELL_SWIPE_MIN_DX (36 px) */
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_evaluate_swipe(100, 80, 135, 80));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_RIGHT, shell_evaluate_swipe(100, 80, 136, 80));
}

TEST_CASE("shell_swipe_tracker preserva clique abaixo de 12px e cancela em 12px", "[core]")
{
    shell_swipe_tracker_t tr;
    shell_swipe_tracker_reset(NULL);
    shell_swipe_tracker_begin(NULL, 0, 0, false);
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(NULL, 100, 0));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_swipe_tracker_end(NULL, 100, 0));

    /* Toque normal (dx = 11 px): mantem clique */
    shell_swipe_tracker_begin(&tr, 100, 80, false);
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(&tr, 111, 80));
    TEST_ASSERT_EQUAL(SHELL_GESTURE_LOCK_NONE, tr.lock);
    TEST_ASSERT_FALSE(tr.click_canceled);
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_swipe_tracker_end(&tr, 111, 80));
    TEST_ASSERT_FALSE(tr.active);

    /* Exatamente 12 px: cancela clique uma unica vez */
    shell_swipe_tracker_begin(&tr, 100, 80, false);
    TEST_ASSERT_TRUE(shell_swipe_tracker_move(&tr, 112, 80));
    TEST_ASSERT_EQUAL(SHELL_GESTURE_LOCK_HORIZONTAL, tr.lock);
    TEST_ASSERT_TRUE(tr.click_canceled);
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(&tr, 125, 80));
    /* Abortado entre 12 e 35 px: sem clique e sem swipe */
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_swipe_tracker_end(&tr, 135, 80));
    TEST_ASSERT_TRUE(tr.click_canceled);

    /* Swipe confirmado exatamente em 36 px (direita e esquerda) */
    shell_swipe_tracker_begin(&tr, 100, 80, false);
    TEST_ASSERT_TRUE(shell_swipe_tracker_move(&tr, 112, 80));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_RIGHT, shell_swipe_tracker_end(&tr, 136, 80));

    shell_swipe_tracker_begin(&tr, 200, 80, false);
    TEST_ASSERT_TRUE(shell_swipe_tracker_move(&tr, 188, 80));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_LEFT, shell_swipe_tracker_end(&tr, 164, 80));
}

TEST_CASE("shell_swipe_tracker trava vertical em listas e bloqueia sliders", "[core]")
{
    shell_swipe_tracker_t tr;

    /* Movimento inicial vertical (dy=12, dx=11) trava vertical ate soltar */
    shell_swipe_tracker_begin(&tr, 150, 80, false);
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(&tr, 161, 92));
    TEST_ASSERT_EQUAL(SHELL_GESTURE_LOCK_VERTICAL, tr.lock);
    TEST_ASSERT_FALSE(tr.click_canceled);
    /* Mesmo arrastando 150 px horizontal depois, nao dispara swipe */
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(&tr, 311, 92));
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_swipe_tracker_end(&tr, 311, 92));

    /* Toque iniciado em slider bloqueia cancelamento e swipe */
    shell_swipe_tracker_begin(&tr, 120, 162, true);
    TEST_ASSERT_EQUAL(SHELL_GESTURE_LOCK_SLIDER, tr.lock);
    TEST_ASSERT_FALSE(shell_swipe_tracker_move(&tr, 240, 162));
    TEST_ASSERT_FALSE(tr.click_canceled);
    TEST_ASSERT_EQUAL(SHELL_SWIPE_NONE, shell_swipe_tracker_end(&tr, 240, 162));
}

TEST_CASE("shell_swipe_tracker detecta flick rapido em 1 unico passo", "[core]")
{
    shell_swipe_tracker_t tr;
    shell_swipe_tracker_begin(&tr, 220, 86, false);
    TEST_ASSERT_EQUAL(SHELL_SWIPE_LEFT, shell_swipe_tracker_end(&tr, 100, 88));
    TEST_ASSERT_TRUE(tr.click_canceled);
    TEST_ASSERT_FALSE(tr.active);
}

TEST_CASE("shell_ui paginacao do modal SD respeita fronteiras", "[core]")
{
    TEST_ASSERT_EQUAL_INT(1, shell_ui_calc_sd_page_count(0, 20));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_calc_sd_page_count(-5, 20));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_calc_sd_page_count(25, 0));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_calc_sd_page_count(1, 20));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_calc_sd_page_count(20, 20));
    TEST_ASSERT_EQUAL_INT(2, shell_ui_calc_sd_page_count(21, 20));
    TEST_ASSERT_EQUAL_INT(2, shell_ui_calc_sd_page_count(40, 20));
    TEST_ASSERT_EQUAL_INT(3, shell_ui_calc_sd_page_count(41, 20));

    TEST_ASSERT_EQUAL_INT(0, shell_ui_clamp_sd_page(-1, 25, 20));
    TEST_ASSERT_EQUAL_INT(0, shell_ui_clamp_sd_page(0, 25, 20));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_clamp_sd_page(1, 25, 20));
    TEST_ASSERT_EQUAL_INT(1, shell_ui_clamp_sd_page(5, 25, 20));
    TEST_ASSERT_EQUAL_INT(0, shell_ui_clamp_sd_page(2, 0, 20));
}
