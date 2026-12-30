#include "unity.h"
#include "ui_keyboard.h"
#include <string.h>

TEST_CASE("ui_keyboard_needs_landscape exige horizontal apenas para TEXT e PASSWORD", "[core][keyboard]")
{
    TEST_ASSERT_TRUE(ui_keyboard_needs_landscape(UI_KBD_MODE_TEXT));
    TEST_ASSERT_TRUE(ui_keyboard_needs_landscape(UI_KBD_MODE_PASSWORD));
    TEST_ASSERT_FALSE(ui_keyboard_needs_landscape(UI_KBD_MODE_NUMBER));
    TEST_ASSERT_FALSE(ui_keyboard_needs_landscape(UI_KBD_MODE_HEX_MAC));
}

TEST_CASE("ui_keyboard_char_allowed respeita os 4 modos dedicados", "[core][keyboard]")
{
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_TEXT, 'a'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_TEXT, ' '));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_TEXT, '~'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_TEXT, (char)0x1F));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_TEXT, (char)0x7F));

    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_PASSWORD, '!'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_PASSWORD, '\n'));

    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, '0'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, '9'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, '.'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, '-'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, 'a'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_NUMBER, ' '));

    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, '0'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, 'f'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, 'F'));
    TEST_ASSERT_TRUE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, ':'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, 'g'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, 'G'));
    TEST_ASSERT_FALSE(ui_keyboard_char_allowed(UI_KBD_MODE_HEX_MAC, '-'));
}

TEST_CASE("ui_keyboard_sanitize_text filtra normaliza e trunca corretamente", "[core][keyboard]")
{
    char out[16];
    TEST_ASSERT_EQUAL_UINT(0, ui_keyboard_sanitize_text(UI_KBD_MODE_TEXT, "abc", NULL, 16, 10));
    TEST_ASSERT_EQUAL_UINT(0, ui_keyboard_sanitize_text(UI_KBD_MODE_TEXT, "abc", out, 0, 10));
    TEST_ASSERT_EQUAL_UINT(0, ui_keyboard_sanitize_text(UI_KBD_MODE_TEXT, NULL, out, sizeof(out), 10));

    size_t n = ui_keyboard_sanitize_text(UI_KBD_MODE_HEX_MAC, "aa:bb:gg12", out, sizeof(out), 12);
    TEST_ASSERT_EQUAL_UINT(8, n);
    TEST_ASSERT_EQUAL_STRING("AA:BB:12", out);

    n = ui_keyboard_sanitize_text(UI_KBD_MODE_NUMBER, "a-12.5x9", out, sizeof(out), 5);
    TEST_ASSERT_EQUAL_UINT(5, n);
    TEST_ASSERT_EQUAL_STRING("-12.5", out);
}

TEST_CASE("ui_keyboard_calc_preview_rect posiciona acima do toque e faz clamp nas bordas", "[core][keyboard]")
{
    /* NULL output nao pode causar crash */
    ui_keyboard_calc_preview_rect(160, 100, 320, 172, false, NULL);

    ui_keyboard_preview_rect_t r;
    /* Centro horizontal em paisagem 320x172 (offset 42 px acima do dedo) */
    ui_keyboard_calc_preview_rect(160, 140, 320, 172, false, &r);
    TEST_ASSERT_EQUAL_INT32(38, r.w);
    TEST_ASSERT_EQUAL_INT32(34, r.h);
    TEST_ASSERT_EQUAL_INT32(141, r.x);
    TEST_ASSERT_EQUAL_INT32(64, r.y);
    TEST_ASSERT_TRUE(r.y + r.h <= 140 - 42);

    /* Borda superior esquerda -> clamp em (2, 2) */
    ui_keyboard_calc_preview_rect(5, 50, 320, 172, false, &r);
    TEST_ASSERT_EQUAL_INT32(2, r.x);
    TEST_ASSERT_EQUAL_INT32(2, r.y);

    /* Borda direita inferior -> clamp dentro da tela */
    ui_keyboard_calc_preview_rect(318, 170, 320, 172, false, &r);
    TEST_ASSERT_EQUAL_INT32(280, r.x);
    TEST_ASSERT_TRUE(r.x + r.w <= 318);
    TEST_ASSERT_TRUE(r.y + r.h <= 170);

    /* Label largo (ex.: Espaco / ABC) */
    ui_keyboard_calc_preview_rect(160, 140, 320, 172, true, &r);
    TEST_ASSERT_EQUAL_INT32(68, r.w);
    TEST_ASSERT_EQUAL_INT32(126, r.x);

    /* Retrato 172x320 -> clamp na borda direita */
    ui_keyboard_calc_preview_rect(170, 200, 172, 320, true, &r);
    TEST_ASSERT_EQUAL_INT32(102, r.x);
    TEST_ASSERT_TRUE(r.x + r.w <= 170);
}

TEST_CASE("ui_keyboard_hit_test_grid mapeia toque proporcional e rejeita fora da grade", "[core][keyboard]")
{
    static const char *const k_map[] = {
        "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
        "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
        "ABC", "z", "x", "c", "v", "b", "n", "m", "BS", "\n",
        "123", ",", "Espaco", ".", "OK", ""
    };
    static const uint8_t k_w[] = {
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1, 1, 1, 1,
        2, 1, 1, 1, 1, 1, 1, 1, 2,
        2, 1, 4, 1, 2
    };
    const uint32_t cnt = (uint32_t)(sizeof(k_w) / sizeof(k_w[0]));

    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(10, 10, 312, 130, NULL, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(10, 10, 312, 130, k_map, NULL, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(10, 10, 0, 130, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(-1, 10, 312, 130, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(10, -1, 312, 130, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(312, 10, 312, 130, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(UI_KBD_BTN_NONE, ui_keyboard_hit_test_grid(10, 130, 312, 130, k_map, k_w, cnt));

    /* Linha 0 (10 teclas iguais): 'q'=0, 'w'=1, 'p'=9 */
    TEST_ASSERT_EQUAL_UINT32(0, ui_keyboard_hit_test_grid(5, 10, 310, 128, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(1, ui_keyboard_hit_test_grid(40, 10, 310, 128, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(9, ui_keyboard_hit_test_grid(305, 10, 310, 128, k_map, k_w, cnt));

    /* Linha 2 (peso total 11): ABC=19 (2), BS=27 (2) */
    TEST_ASSERT_EQUAL_UINT32(19, ui_keyboard_hit_test_grid(20, 80, 310, 128, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(27, ui_keyboard_hit_test_grid(300, 80, 310, 128, k_map, k_w, cnt));

    /* Linha 3 (peso total 10): Espaco=30 (4), OK=32 (2) */
    TEST_ASSERT_EQUAL_UINT32(30, ui_keyboard_hit_test_grid(155, 120, 310, 128, k_map, k_w, cnt));
    TEST_ASSERT_EQUAL_UINT32(32, ui_keyboard_hit_test_grid(295, 120, 310, 128, k_map, k_w, cnt));
}
