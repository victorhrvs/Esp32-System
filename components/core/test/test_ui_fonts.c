#include "unity.h"
#include "ui_fonts.h"

TEST_CASE("ui_fonts resolve ASCII, simbolos e todos os acentos PT-BR em 10/12/14/16", "[core][ui_fonts]")
{
    ui_fonts_init();

    const lv_font_t *fonts[4] = {&ui_font_10, &ui_font_12, &ui_font_14, &ui_font_16};
    /* á à ã â é è ê í ì ó ò ô õ ú ù ç Á À Ã Â É È Ê Í Ì Ó Ò Ô Õ Ú Ù Ç */
    static const uint32_t k_ptbr_cps[] = {
        0x00E1, 0x00E0, 0x00E3, 0x00E2,
        0x00E9, 0x00E8, 0x00EA,
        0x00ED, 0x00EC,
        0x00F3, 0x00F2, 0x00F4, 0x00F5,
        0x00FA, 0x00F9,
        0x00E7,
        0x00C1, 0x00C0, 0x00C3, 0x00C2,
        0x00C9, 0x00C8, 0x00CA,
        0x00CD, 0x00CC,
        0x00D3, 0x00D2, 0x00D4, 0x00D5,
        0x00DA, 0x00D9,
        0x00C7,
        0x00B0, /* grau ° */
    };

    for (size_t fi = 0; fi < 4; fi++) {
        lv_font_glyph_dsc_t g;
        TEST_ASSERT_TRUE(lv_font_get_glyph_dsc(fonts[fi], &g, 'A', 0));
        TEST_ASSERT_TRUE(g.box_w > 0 && g.box_h > 0);
        TEST_ASSERT_TRUE(lv_font_get_glyph_dsc(fonts[fi], &g, 0xF1EB, 0)); /* LV_SYMBOL_WIFI */
        TEST_ASSERT_TRUE(g.box_w > 0 && g.box_h > 0);

        for (size_t ci = 0; ci < sizeof(k_ptbr_cps) / sizeof(k_ptbr_cps[0]); ci++) {
            TEST_ASSERT_TRUE_MESSAGE(
                lv_font_get_glyph_dsc(fonts[fi], &g, k_ptbr_cps[ci], 0),
                "Missing PT-BR glyph in ui_font");
            TEST_ASSERT_TRUE(g.box_w > 0 && g.box_h > 0);
        }
    }
}
