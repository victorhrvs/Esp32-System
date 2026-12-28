#include "ui_fonts.h"

extern const lv_font_t ui_font_latin1_10;
extern const lv_font_t ui_font_latin1_12;
extern const lv_font_t ui_font_latin1_14;
extern const lv_font_t ui_font_latin1_16;

lv_font_t ui_font_10;
lv_font_t ui_font_12;
lv_font_t ui_font_14;
lv_font_t ui_font_16;

static bool s_inited = false;

void ui_fonts_init(void)
{
    if (s_inited) {
        return;
    }

    ui_font_10 = lv_font_montserrat_10;
    ui_font_10.fallback = &ui_font_latin1_10;

    ui_font_12 = lv_font_montserrat_12;
    ui_font_12.fallback = &ui_font_latin1_12;

    ui_font_14 = lv_font_montserrat_14;
    ui_font_14.fallback = &ui_font_latin1_14;

    ui_font_16 = lv_font_montserrat_16;
    ui_font_16.fallback = &ui_font_latin1_16;

    s_inited = true;
}
