#include "ui_theme.h"
#include "system_config_storage.h"

#include <stddef.h>

static const ui_theme_t k_themes[UI_THEME_COUNT] = {
    [UI_THEME_GRAPHITE] = {
        .id = UI_THEME_GRAPHITE,
        .name = "Grafite Fosco",
        .subtitle = "Soft UI sóbrio",

        .bg_screen      = 0x12151B,
        .bg_overlay     = 0x12151B,
        .bg_status_bar  = 0x12151B,
        .status_divider = 0x222731,
        .bg_title_bar   = 0x161920,
        .list_bg        = 0x161920,
        .list_border    = 0x262C37,

        .item_bg             = 0x1C2029,
        .item_pressed        = 0x252B37,
        .item_border         = 0x2B3240,
        .card_top            = 0x1E222B,
        .card_bottom         = 0x171A21,
        .card_border         = 0x2B3240,
        .card_pressed_top    = 0x222834,
        .card_pressed_border = 0x5E81AC,

        .text_primary   = 0xF1F5F9,
        .text_secondary = 0x8A94A6,
        .text_muted     = 0x677285,
        .icon_color     = 0xDCE3EE,
        .accent         = 0x5E81AC,
        .accent_text    = 0x88A9D1,
        .dot_active     = 0xDCE3EE,
        .dot_inactive   = 0x39414E,

        .launcher_use_app_accents = false,
        .launcher_show_icon_badge = false,
    },
    [UI_THEME_CLASSIC] = {
        .id = UI_THEME_CLASSIC,
        .name = "Clássico",
        .subtitle = "Colorido atual",

        .bg_screen      = 0x0B0D12,
        .bg_overlay     = 0x121218,
        .bg_status_bar  = 0x0F131C,
        .status_divider = 0x242A38,
        .bg_title_bar   = 0x141822,
        .list_bg        = 0x16161E,
        .list_border    = 0x2D2F3C,

        .item_bg             = 0x232330,
        .item_pressed        = 0x303446,
        .item_border         = 0x3C3C50,
        .card_top            = 0x151822,
        .card_bottom         = 0x13161F,
        .card_border         = 0x3C3C50,
        .card_pressed_top    = 0x252B3C,
        .card_pressed_border = 0x0A84FF,

        .text_primary   = 0xF8FAFF,
        .text_secondary = 0x919BAF,
        .text_muted     = 0x737D91,
        .icon_color     = 0xDCE3EC,
        .accent         = 0x008CFF,
        .accent_text    = 0x00B4FF,
        .dot_active     = 0x0A84FF,
        .dot_inactive   = 0x444858,

        .launcher_use_app_accents = true,
        .launcher_show_icon_badge = true,
    },
    [UI_THEME_GRAPHITE_DARK] = {
        .id = UI_THEME_GRAPHITE_DARK,
        .name = "Grafite Escuro",
        .subtitle = "Soft UI escuro",

        .bg_screen      = 0x080A0D,
        .bg_overlay     = 0x080A0D,
        .bg_status_bar  = 0x080A0D,
        .status_divider = 0x171B23,
        .bg_title_bar   = 0x0C0E13,
        .list_bg        = 0x0C0E13,
        .list_border    = 0x1B202A,

        .item_bg             = 0x11141B,
        .item_pressed        = 0x181D27,
        .item_border         = 0x1E2430,
        .card_top            = 0x13161D,
        .card_bottom         = 0x0D1016,
        .card_border         = 0x1F2531,
        .card_pressed_top    = 0x171C26,
        .card_pressed_border = 0x4E6E96,

        .text_primary   = 0xE6ECF5,
        .text_secondary = 0x788296,
        .text_muted     = 0x556072,
        .icon_color     = 0xCFD8E6,
        .accent         = 0x4E6E96,
        .accent_text    = 0x7899C2,
        .dot_active     = 0xCFD8E6,
        .dot_inactive   = 0x2B323E,

        .launcher_use_app_accents = false,
        .launcher_show_icon_badge = false,
    },
};

static uint8_t s_active_theme_id = UI_THEME_GRAPHITE;

void ui_theme_init(void)
{
    uint8_t saved = system_config_load_theme(UI_THEME_GRAPHITE);
    s_active_theme_id = ui_theme_is_valid(saved) ? saved : (uint8_t)UI_THEME_GRAPHITE;
}

bool ui_theme_is_valid(uint8_t id)
{
    return (id < (uint8_t)UI_THEME_COUNT);
}

uint8_t ui_theme_get_count(void)
{
    return (uint8_t)UI_THEME_COUNT;
}

const ui_theme_t *ui_theme_get_by_id(uint8_t id)
{
    if (!ui_theme_is_valid(id)) {
        return NULL;
    }
    return &k_themes[id];
}

const ui_theme_t *ui_theme_get_active(void)
{
    return &k_themes[ui_theme_is_valid(s_active_theme_id) ? s_active_theme_id : (uint8_t)UI_THEME_GRAPHITE];
}

uint8_t ui_theme_get_active_id(void)
{
    return s_active_theme_id;
}

bool ui_theme_set_active(uint8_t id, bool persist)
{
    if (!ui_theme_is_valid(id)) {
        return false;
    }
    s_active_theme_id = id;
    if (persist) {
        return system_config_save_theme(id);
    }
    return true;
}
