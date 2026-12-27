#include "unity.h"
#include "hid_input.h"
#include <string.h>

TEST_CASE("hid_resolve_back_action respeita hierarquia completa e fronteiras", "[core][hid]")
{
    TEST_ASSERT_EQUAL_INT(HID_BACK_NONE, hid_resolve_back_action(NULL));

    hid_back_context_t ctx = {
        .has_modal = true,
        .editing_slider = true,
        .ota_busy = true,
        .sub_depth = 2,
        .app_active = true,
        .current_col = 2,
        .exit_confirm_col = 0,
        .first_app_col = 1,
    };
    TEST_ASSERT_EQUAL_INT(HID_BACK_CLOSE_MODAL, hid_resolve_back_action(&ctx));

    ctx.has_modal = false;
    TEST_ASSERT_EQUAL_INT(HID_BACK_EXIT_SLIDER_EDIT, hid_resolve_back_action(&ctx));

    ctx.editing_slider = false;
    TEST_ASSERT_EQUAL_INT(HID_BACK_NONE, hid_resolve_back_action(&ctx));

    ctx.ota_busy = false;
    TEST_ASSERT_EQUAL_INT(HID_BACK_POP_SUBSCREEN, hid_resolve_back_action(&ctx));

    ctx.sub_depth = 0;
    /* Pagina 2 do app -> volta 1 pagina (para Pagina 1) */
    TEST_ASSERT_EQUAL_INT(HID_BACK_PREV_PAGE, hid_resolve_back_action(&ctx));

    /* Pagina 1 do app -> abre confirmacao de saida */
    ctx.current_col = 1;
    TEST_ASSERT_EQUAL_INT(HID_BACK_OPEN_EXIT_CONFIRM, hid_resolve_back_action(&ctx));

    /* Tela "Sair de <App>?" -> BACK novamente retorna para o app */
    ctx.current_col = 0;
    TEST_ASSERT_EQUAL_INT(HID_BACK_CANCEL_EXIT_CONFIRM, hid_resolve_back_action(&ctx));

    /* Launcher pagina 0 -> nada; pagina > 0 -> volta pagina */
    ctx.app_active = false;
    ctx.current_col = 0;
    TEST_ASSERT_EQUAL_INT(HID_BACK_NONE, hid_resolve_back_action(&ctx));
    ctx.current_col = 1;
    TEST_ASSERT_EQUAL_INT(HID_BACK_PREV_PAGE, hid_resolve_back_action(&ctx));
}

TEST_CASE("hid_stick_nav_step aplica deadzone histerese repeat e wraparound uint32", "[core][hid]")
{
    hid_stick_nav_t nav;
    bool rep = false;
    hid_stick_nav_reset(&nav);

    TEST_ASSERT_EQUAL_INT(HID_ACTION_NONE, hid_stick_nav_step(NULL, 1000, 0, false, false, false, false, 0, &rep));

    /* Dentro da deadzone (349 < 350) */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_NONE, hid_stick_nav_step(&nav, 349, 0, false, false, false, false, 100, &rep));
    TEST_ASSERT_FALSE(rep);

    /* Limiar exato da deadzone */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_RIGHT, hid_stick_nav_step(&nav, 350, 0, false, false, false, false, 100, &rep));
    TEST_ASSERT_FALSE(rep);

    /* Histerese: 250 ainda mantem ativo (> 220), antes do delay nao repete */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_NONE, hid_stick_nav_step(&nav, 250, 0, false, false, false, false, 479, &rep));
    /* Delay exato (380 ms) -> primeira repeticao */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_RIGHT, hid_stick_nav_step(&nav, 250, 0, false, false, false, false, 480, &rep));
    TEST_ASSERT_TRUE(rep);

    /* Proxima repeticao em 130 ms */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_NONE, hid_stick_nav_step(&nav, 250, 0, false, false, false, false, 609, &rep));
    TEST_ASSERT_EQUAL_INT(HID_ACTION_RIGHT, hid_stick_nav_step(&nav, 250, 0, false, false, false, false, 610, &rep));
    TEST_ASSERT_TRUE(rep);

    /* Queda abaixo da histerese (219 < 220) reseta */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_NONE, hid_stick_nav_step(&nav, 219, 0, false, false, false, false, 650, &rep));

    /* Wraparound uint32_t */
    TEST_ASSERT_EQUAL_INT(HID_ACTION_UP, hid_stick_nav_step(&nav, 0, -900, false, false, false, false, 0xFFFFFF00U, &rep));
    TEST_ASSERT_FALSE(rep);
    TEST_ASSERT_EQUAL_INT(HID_ACTION_UP, hid_stick_nav_step(&nav, 0, -900, false, false, false, false, 0x00000080U, &rep));
    TEST_ASSERT_TRUE(rep);
}

TEST_CASE("hid_kbd_parse_report mapeia teclas e evita repeticao indevida", "[core][hid]")
{
    hid_action_t acts[4];
    uint8_t prev[6] = {0};
    uint8_t curr[6] = {0};

    TEST_ASSERT_EQUAL_INT(0, hid_kbd_parse_report(NULL, 8, prev, 6, acts, 4, curr, 6));
    TEST_ASSERT_EQUAL_INT(0, hid_kbd_parse_report(curr, 2, prev, 6, acts, 4, curr, 6));

    uint8_t rpt1[8] = {0, 0, 0x52, 0x28, 0x29, 0, 0, 0}; /* UP, ENTER, ESC */
    int n = hid_kbd_parse_report(rpt1, sizeof(rpt1), prev, 6, acts, 4, curr, 6);
    TEST_ASSERT_EQUAL_INT(3, n);
    TEST_ASSERT_EQUAL_INT(HID_ACTION_UP, acts[0]);
    TEST_ASSERT_EQUAL_INT(HID_ACTION_ENTER, acts[1]);
    TEST_ASSERT_EQUAL_INT(HID_ACTION_BACK, acts[2]);

    /* Mesmo relatorio mantido -> 0 novos eventos */
    n = hid_kbd_parse_report(rpt1, sizeof(rpt1), curr, 6, acts, 4, prev, 6);
    TEST_ASSERT_EQUAL_INT(0, n);
}

TEST_CASE("hid_mouse_parse_report e hid_gamepad_parse_report validam bordas", "[core][hid]")
{
    hid_mouse_state_t ms;
    TEST_ASSERT_FALSE(hid_mouse_parse_report(NULL, 4, &ms));
    uint8_t short_m[2] = {1, 2};
    TEST_ASSERT_FALSE(hid_mouse_parse_report(short_m, sizeof(short_m), &ms));

    uint8_t m4[4] = {0x09, 0xFB, 0x0A, 0xFE}; /* left=1, dx=-5, dy=10, wheel=-2 */
    TEST_ASSERT_TRUE(hid_mouse_parse_report(m4, sizeof(m4), &ms));
    TEST_ASSERT_EQUAL_UINT8(0x01, ms.buttons);
    TEST_ASSERT_EQUAL_INT16(-5, ms.dx);
    TEST_ASSERT_EQUAL_INT16(10, ms.dy);
    TEST_ASSERT_EQUAL_INT8(-2, ms.wheel);

    uint16_t btns = 0;
    int16_t ax = 0, ay = 0;
    bool u = false, d = false, l = false, r = false;
    TEST_ASSERT_FALSE(hid_gamepad_parse_report(NULL, 5, &btns, &ax, &ay, &u, &d, &l, &r));
    uint8_t gp[5] = {(uint8_t)-127, 127, 1, 0x05, 0x02}; /* up-right hat */
    TEST_ASSERT_TRUE(hid_gamepad_parse_report(gp, sizeof(gp), &btns, &ax, &ay, &u, &d, &l, &r));
    TEST_ASSERT_EQUAL_INT16(-1000, ax);
    TEST_ASSERT_EQUAL_INT16(1000, ay);
    TEST_ASSERT_TRUE(u && r && !d && !l);
    TEST_ASSERT_EQUAL_UINT16(0x0205, btns);
}

TEST_CASE("hid_focus_sort_items ordena visualmente e preserva bloco rolavel acima do rodape", "[core][hid]")
{
    /* Guardas de borda */
    hid_focus_sort_items(NULL, 5);
    hid_focus_item_t single = { .group_y = 10, .cy = 10, .cx = 20, .user_ptr = (void *)1 };
    hid_focus_sort_items(&single, 1);
    TEST_ASSERT_EQUAL_PTR((void *)1, single.user_ptr);

    /* Mistura: botao topo fora da lista (y=15), lista rolavel (group_y=30) com item
     * fora do viewport (cy=320), e slider fixo na base (y=155). */
    hid_focus_item_t items[5] = {
        { .scroll_group_id = 0U,   .group_y = 155, .cy = 155, .cx = 160, .clickable = true,  .user_ptr = (void *)5 },
        { .scroll_group_id = 100U, .group_y = 30,  .cy = 320, .cx = 160, .clickable = true,  .user_ptr = (void *)4 },
        { .scroll_group_id = 100U, .group_y = 30,  .cy = 60,  .cx = 250, .clickable = false, .user_ptr = (void *)3 },
        { .scroll_group_id = 100U, .group_y = 30,  .cy = 55,  .cx = 100, .clickable = false, .user_ptr = (void *)2 },
        { .scroll_group_id = 0U,   .group_y = 15,  .cy = 15,  .cx = 40,  .clickable = true,  .user_ptr = (void *)1 },
    };

    hid_focus_sort_items(items, 5);
    /* Ordem esperada: topo(1), lista linha 60 esq(2) -> dir(3) (tolerancia +-10px),
     * lista offscreen(4), slider base(5) */
    TEST_ASSERT_EQUAL_PTR((void *)1, items[0].user_ptr);
    TEST_ASSERT_EQUAL_PTR((void *)2, items[1].user_ptr);
    TEST_ASSERT_EQUAL_PTR((void *)3, items[2].user_ptr);
    TEST_ASSERT_EQUAL_PTR((void *)4, items[3].user_ptr);
    TEST_ASSERT_EQUAL_PTR((void *)5, items[4].user_ptr);
}

TEST_CASE("hid_focus_step trata foco inicial extremos sem wrap e navegacao 2D", "[core][hid]")
{
    /* Lista vazia */
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_EDGE_LEFT, hid_focus_step(NULL, 0, -1, HID_ACTION_LEFT).kind);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_EDGE_RIGHT, hid_focus_step(NULL, 0, -1, HID_ACTION_RIGHT).kind);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_NONE, hid_focus_step(NULL, 0, -1, HID_ACTION_DOWN).kind);

    /* Grade:
     * Row 0: [0] cx=60,  [1] cx=160, [2] cx=260
     * Row 1: [3] cx=160
     * Row 2: [4] cx=160
     */
    hid_focus_item_t items[5] = {
        { .scroll_group_id = 0U, .group_y = 50,  .cy = 50,  .cx = 60,  .clickable = true,  .user_ptr = (void *)0 },
        { .scroll_group_id = 0U, .group_y = 50,  .cy = 52,  .cx = 160, .clickable = true,  .user_ptr = (void *)1 },
        { .scroll_group_id = 0U, .group_y = 50,  .cy = 48,  .cx = 260, .clickable = true,  .user_ptr = (void *)2 },
        { .scroll_group_id = 0U, .group_y = 100, .cy = 100, .cx = 160, .clickable = false, .user_ptr = (void *)3 },
        { .scroll_group_id = 0U, .group_y = 150, .cy = 150, .cx = 160, .clickable = true,  .user_ptr = (void *)4 },
    };
    hid_focus_sort_items(items, 5);

    /* Sem foco: DOWN -> 0 (topo), UP -> 4 (base) */
    hid_focus_move_t mv = hid_focus_step(items, 5, -1, HID_ACTION_DOWN);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(0, mv.target_index);

    mv = hid_focus_step(items, 5, -1, HID_ACTION_UP);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(4, mv.target_index);

    /* Extremos sem wraparound */
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_NONE, hid_focus_step(items, 5, 0, HID_ACTION_UP).kind);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_NONE, hid_focus_step(items, 5, 2, HID_ACTION_UP).kind);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_NONE, hid_focus_step(items, 5, 4, HID_ACTION_DOWN).kind);

    /* Horizontal na linha 0 + bordas de pagina */
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_EDGE_LEFT, hid_focus_step(items, 5, 0, HID_ACTION_LEFT).kind);
    mv = hid_focus_step(items, 5, 0, HID_ACTION_RIGHT);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(1, mv.target_index);
    mv = hid_focus_step(items, 5, 1, HID_ACTION_RIGHT);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(2, mv.target_index);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_EDGE_RIGHT, hid_focus_step(items, 5, 2, HID_ACTION_RIGHT).kind);

    /* Vertical entre linha 1 (cx=160) e linha 0 escolhe item mais proximo em X (idx 1) */
    mv = hid_focus_step(items, 5, 3, HID_ACTION_UP);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(1, mv.target_index);

    /* Vertical de cima para baixo */
    mv = hid_focus_step(items, 5, 3, HID_ACTION_DOWN);
    TEST_ASSERT_EQUAL_INT(HID_FOCUS_MOVE_TO, mv.kind);
    TEST_ASSERT_EQUAL_INT(4, mv.target_index);
}

TEST_CASE("hid_kbd_parse_chars decodifica ASCII shift teclas especiais e dedup", "[core][hid]")
{
    char out[6];
    uint8_t prev[6] = {0};

    TEST_ASSERT_EQUAL_INT(0, hid_kbd_parse_chars(NULL, 8, prev, 6, out, 6));
    uint8_t short_rpt[2] = {0, 0};
    TEST_ASSERT_EQUAL_INT(0, hid_kbd_parse_chars(short_rpt, 2, prev, 6, out, 6));
    TEST_ASSERT_EQUAL_INT(0, hid_kbd_parse_chars(short_rpt, 8, prev, 6, NULL, 6));

    /* 'a' (0x04), '1' (0x1E), Space (0x2C), Backspace (0x2A), Enter (0x28), Esc (0x29) */
    uint8_t rpt_lo[8] = {0x00, 0x00, 0x04, 0x1E, 0x2C, 0x2A, 0x28, 0x29};
    int n = hid_kbd_parse_chars(rpt_lo, sizeof(rpt_lo), prev, 6, out, 6);
    TEST_ASSERT_EQUAL_INT(6, n);
    TEST_ASSERT_EQUAL_CHAR('a', out[0]);
    TEST_ASSERT_EQUAL_CHAR('1', out[1]);
    TEST_ASSERT_EQUAL_CHAR(' ', out[2]);
    TEST_ASSERT_EQUAL_CHAR('\b', out[3]);
    TEST_ASSERT_EQUAL_CHAR('\n', out[4]);
    TEST_ASSERT_EQUAL_CHAR((char)0x1B, out[5]);

    /* Left Shift (0x02): 'Z' (0x1D), '!' (0x1E), '@' (0x1F) */
    uint8_t rpt_ls[8] = {0x02, 0x00, 0x1D, 0x1E, 0x1F, 0, 0, 0};
    n = hid_kbd_parse_chars(rpt_ls, sizeof(rpt_ls), prev, 6, out, 6);
    TEST_ASSERT_EQUAL_INT(3, n);
    TEST_ASSERT_EQUAL_CHAR('Z', out[0]);
    TEST_ASSERT_EQUAL_CHAR('!', out[1]);
    TEST_ASSERT_EQUAL_CHAR('@', out[2]);

    /* Right Shift (0x20): '#' (0x20), ':' (0x33), mantem 'Z' ja pressionado em prev */
    uint8_t held[6] = {0x1D, 0, 0, 0, 0, 0};
    uint8_t rpt_rs[8] = {0x20, 0x00, 0x1D, 0x20, 0x33, 0, 0, 0};
    n = hid_kbd_parse_chars(rpt_rs, sizeof(rpt_rs), held, 6, out, 6);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_CHAR('#', out[0]);
    TEST_ASSERT_EQUAL_CHAR(':', out[1]);
}
