#ifndef UI_THEME_H
#define UI_THEME_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_THEME_GRAPHITE      = 0, /* Grafite Fosco Monocromático (Soft UI ultra-leve, padrão) */
    UI_THEME_CLASSIC       = 1, /* Clássico colorido com badges squircle */
    UI_THEME_GRAPHITE_DARK = 2, /* Grafite Escuro (Soft UI noturno de baixo brilho) */
    UI_THEME_COUNT
} ui_theme_id_t;

typedef struct {
    uint8_t id;
    const char *name;
    const char *subtitle;

    /* Superfícies (RGB24 0xRRGGBB, armazenadas em Flash — 0 B extra de RAM) */
    uint32_t bg_screen;
    uint32_t bg_overlay;
    uint32_t bg_status_bar;
    uint32_t status_divider;
    uint32_t bg_title_bar;
    uint32_t list_bg;
    uint32_t list_border;

    /* Itens de lista e cards */
    uint32_t item_bg;
    uint32_t item_pressed;
    uint32_t item_border;
    uint32_t card_top;
    uint32_t card_bottom;
    uint32_t card_border;
    uint32_t card_pressed_top;
    uint32_t card_pressed_border;

    /* Texto, ícones e destaque */
    uint32_t text_primary;
    uint32_t text_secondary;
    uint32_t text_muted;
    uint32_t icon_color;
    uint32_t accent;
    uint32_t accent_text;
    uint32_t dot_active;
    uint32_t dot_inactive;

    /* Comportamento específico do Launcher */
    bool launcher_use_app_accents;
    bool launcher_show_icon_badge;
} ui_theme_t;

void ui_theme_init(void);
bool ui_theme_is_valid(uint8_t id);
uint8_t ui_theme_get_count(void);
const ui_theme_t *ui_theme_get_by_id(uint8_t id);
const ui_theme_t *ui_theme_get_active(void);
uint8_t ui_theme_get_active_id(void);
bool ui_theme_set_active(uint8_t id, bool persist);

#ifdef __cplusplus
}
#endif

#endif /* UI_THEME_H */
