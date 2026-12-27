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
