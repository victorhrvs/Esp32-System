#ifndef UI_FONTS_H
#define UI_FONTS_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fontes compartilhadas Montserrat (10, 12, 14 e 16 px) com fallback automatico
 * para o bloco Latin-1 (U+00A0..U+00FF: acentos PT-BR, c-cedilha e pontuacao).
 *
 * Chame ui_fonts_init() uma vez apos lv_init() (feito automaticamente em shell_ui_init()).
 */
extern lv_font_t ui_font_10;
extern lv_font_t ui_font_12;
extern lv_font_t ui_font_14;
extern lv_font_t ui_font_16;

void ui_fonts_init(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_FONTS_H */
