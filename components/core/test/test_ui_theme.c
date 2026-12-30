#include "unity.h"
#include "ui_theme.h"
#include "system_config_storage.h"

TEST_CASE("ui_theme padrao e Grafite Fosco sem badge e com paleta valida", "[core]")
{
    TEST_ASSERT_TRUE(system_config_save_theme(UI_THEME_GRAPHITE));
    ui_theme_init();

    TEST_ASSERT_GREATER_OR_EQUAL_UINT8(3U, ui_theme_get_count());
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_GRAPHITE, ui_theme_get_active_id());

    const ui_theme_t *g = ui_theme_get_active();
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_EQUAL_STRING("Grafite Fosco", g->name);
    TEST_ASSERT_FALSE(g->launcher_use_app_accents);
    TEST_ASSERT_FALSE(g->launcher_show_icon_badge);

    const ui_theme_t *gd = ui_theme_get_by_id(UI_THEME_GRAPHITE_DARK);
    TEST_ASSERT_NOT_NULL(gd);
    TEST_ASSERT_EQUAL_STRING("Grafite Escuro", gd->name);
    TEST_ASSERT_FALSE(gd->launcher_use_app_accents);
    TEST_ASSERT_FALSE(gd->launcher_show_icon_badge);

    const ui_theme_t *c = ui_theme_get_by_id(UI_THEME_CLASSIC);
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_STRING("Clássico", c->name);
    TEST_ASSERT_TRUE(c->launcher_use_app_accents);
    TEST_ASSERT_TRUE(c->launcher_show_icon_badge);
}

TEST_CASE("ui_theme valida limites, troca e persistencia em storage", "[core]")
{
    TEST_ASSERT_TRUE(ui_theme_is_valid(UI_THEME_GRAPHITE));
    TEST_ASSERT_TRUE(ui_theme_is_valid(UI_THEME_CLASSIC));
    TEST_ASSERT_TRUE(ui_theme_is_valid(UI_THEME_GRAPHITE_DARK));
    TEST_ASSERT_FALSE(ui_theme_is_valid(UI_THEME_COUNT));
    TEST_ASSERT_FALSE(ui_theme_is_valid(255U));
    TEST_ASSERT_NULL(ui_theme_get_by_id(UI_THEME_COUNT));
    TEST_ASSERT_NULL(ui_theme_get_by_id(255U));

    TEST_ASSERT_TRUE(ui_theme_set_active(UI_THEME_CLASSIC, true));
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_CLASSIC, ui_theme_get_active_id());
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_CLASSIC, system_config_load_theme(UI_THEME_GRAPHITE));

    TEST_ASSERT_TRUE(ui_theme_set_active(UI_THEME_GRAPHITE_DARK, true));
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_GRAPHITE_DARK, ui_theme_get_active_id());
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_GRAPHITE_DARK, system_config_load_theme(UI_THEME_GRAPHITE));

    /* ID invalido nao altera tema ativo */
    TEST_ASSERT_FALSE(ui_theme_set_active(UI_THEME_COUNT, true));
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_GRAPHITE_DARK, ui_theme_get_active_id());

    /* Recarregar de NVS com valor invalido cai no padrao Grafite Fosco */
    TEST_ASSERT_TRUE(system_config_save_theme(99U));
    ui_theme_init();
    TEST_ASSERT_EQUAL_UINT8(UI_THEME_GRAPHITE, ui_theme_get_active_id());

    /* Restaura Grafite Fosco salvo */
    TEST_ASSERT_TRUE(ui_theme_set_active(UI_THEME_GRAPHITE, true));
}
