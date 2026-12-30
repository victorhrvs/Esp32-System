#include "ui_keyboard.h"
#include "ui_fonts.h"

#include <string.h>

#define UI_KBD_DEFAULT_MAX_LEN 64U
#define UI_KBD_MAX_BUF_LEN     128U

bool ui_keyboard_needs_landscape(ui_keyboard_mode_t mode)
{
    return (mode == UI_KBD_MODE_TEXT || mode == UI_KBD_MODE_PASSWORD);
}

bool ui_keyboard_char_allowed(ui_keyboard_mode_t mode, char ch)
{
    unsigned char uc = (unsigned char)ch;
    switch (mode) {
        case UI_KBD_MODE_TEXT:
        case UI_KBD_MODE_PASSWORD:
            return (uc >= 0x20U && uc <= 0x7EU);
        case UI_KBD_MODE_NUMBER:
            return (uc >= '0' && uc <= '9') || uc == '.' || uc == '-';
        case UI_KBD_MODE_HEX_MAC:
            return (uc >= '0' && uc <= '9') ||
                   (uc >= 'A' && uc <= 'F') ||
                   (uc >= 'a' && uc <= 'f') ||
                   uc == ':';
        default:
            return false;
    }
}

static char normalize_char(ui_keyboard_mode_t mode, char ch)
{
    if (mode == UI_KBD_MODE_HEX_MAC && ch >= 'a' && ch <= 'f') {
        return (char)(ch - ('a' - 'A'));
    }
    return ch;
}

size_t ui_keyboard_sanitize_text(ui_keyboard_mode_t mode,
                                 const char *in,
                                 char *out,
                                 size_t out_cap,
                                 uint16_t max_len)
{
    if (out == NULL || out_cap == 0U) {
        return 0U;
    }
    out[0] = '\0';
    if (in == NULL) {
        return 0U;
    }
    size_t limit = out_cap - 1U;
    if (max_len > 0U && (size_t)max_len < limit) {
        limit = (size_t)max_len;
    }
    size_t w = 0U;
    for (size_t r = 0U; in[r] != '\0' && w < limit; r++) {
        if (ui_keyboard_char_allowed(mode, in[r])) {
            out[w++] = normalize_char(mode, in[r]);
        }
    }
    out[w] = '\0';
    return w;
}

void ui_keyboard_calc_preview_rect(int32_t touch_x,
                                   int32_t touch_y,
                                   int32_t disp_w,
                                   int32_t disp_h,
                                   bool wide_label,
                                   ui_keyboard_preview_rect_t *out)
{
    if (out == NULL) {
        return;
    }
    if (disp_w <= 0) disp_w = 320;
    if (disp_h <= 0) disp_h = 172;

    int32_t w = wide_label ? 68 : 38;
    int32_t h = 34;
    if (w > disp_w - 4) {
        w = (disp_w > 4) ? (disp_w - 4) : disp_w;
    }
    if (h > disp_h - 4) {
        h = (disp_h > 4) ? (disp_h - 4) : disp_h;
    }

    int32_t x = touch_x - (w / 2);
    int32_t max_x = disp_w - w - 2;
    if (x < 2) x = 2;
    if (max_x >= 2 && x > max_x) x = max_x;

    int32_t y = touch_y - h - 42;
    int32_t max_y = disp_h - h - 2;
    if (y < 2) y = 2;
    if (max_y >= 2 && y > max_y) y = max_y;

    out->x = x;
    out->y = y;
    out->w = w;
    out->h = h;
}

uint32_t ui_keyboard_hit_test_grid(int32_t rel_x,
                                   int32_t rel_y,
                                   int32_t grid_w,
                                   int32_t grid_h,
                                   const char *const *map,
                                   const uint8_t *widths,
                                   uint32_t btn_cnt)
{
    if (map == NULL || widths == NULL || btn_cnt == 0U || grid_w <= 0 || grid_h <= 0) {
        return UI_KBD_BTN_NONE;
    }
    if (rel_x < 0 || rel_y < 0 || rel_x >= grid_w || rel_y >= grid_h) {
        return UI_KBD_BTN_NONE;
    }

    uint32_t row_cnt = 1U;
    for (uint32_t i = 0U; map[i] != NULL && map[i][0] != '\0'; i++) {
        if (strcmp(map[i], "\n") == 0) {
            row_cnt++;
        }
    }

    uint32_t target_row = (uint32_t)(((int64_t)rel_y * (int64_t)row_cnt) / (int64_t)grid_h);
    if (target_row >= row_cnt) {
        target_row = row_cnt - 1U;
    }

    uint32_t cur_row = 0U;
    uint32_t btn_idx = 0U;
    uint32_t row_start_btn = 0U;
    uint32_t row_end_btn = 0U;
    uint32_t row_weight = 0U;
    bool in_target = (target_row == 0U);

    for (uint32_t i = 0U; map[i] != NULL && map[i][0] != '\0'; i++) {
        if (strcmp(map[i], "\n") == 0) {
            if (in_target) {
                row_end_btn = btn_idx;
                in_target = false;
                break;
            }
            cur_row++;
            if (cur_row == target_row) {
                row_start_btn = btn_idx;
                in_target = true;
            }
            continue;
        }
        if (btn_idx >= btn_cnt) {
            break;
        }
        if (in_target) {
            uint32_t w = (widths[btn_idx] > 0U) ? (uint32_t)widths[btn_idx] : 1U;
            row_weight += w;
        }
        btn_idx++;
    }
    if (in_target) {
        row_end_btn = btn_idx;
    }
    if (row_weight == 0U || row_end_btn <= row_start_btn) {
        return UI_KBD_BTN_NONE;
    }

    uint32_t acc = 0U;
    for (uint32_t b = row_start_btn; b < row_end_btn; b++) {
        uint32_t w = (widths[b] > 0U) ? (uint32_t)widths[b] : 1U;
        acc += w;
        int32_t x_end = (int32_t)(((int64_t)acc * (int64_t)grid_w) / (int64_t)row_weight);
        if (rel_x < x_end || b + 1U == row_end_btn) {
            return b;
        }
    }
    return UI_KBD_BTN_NONE;
}

#ifndef HOST_TESTING
#include "lvgl.h"
#include "ui_fonts.h"

typedef enum {
    KBD_PAGE_LOWER = 0,
    KBD_PAGE_UPPER,
    KBD_PAGE_SYM,
} kbd_text_page_t;

typedef enum {
    KBD_FOCUS_MATRIX = 0,
    KBD_FOCUS_CANCEL,
    KBD_FOCUS_EYE,
} kbd_focus_zone_t;

static const char *const k_map_lower[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    "123", ",", "Espaco", ".", "OK", ""
};

#define KBD_CT(w)     ((lv_buttonmatrix_ctrl_t)((w) | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT))
#define KBD_CT_REP(w) ((lv_buttonmatrix_ctrl_t)((w) | LV_BUTTONMATRIX_CTRL_CLICK_TRIG))
#define KBD_CT_OK     ((lv_buttonmatrix_ctrl_t)(2 | LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT))

static const lv_buttonmatrix_ctrl_t k_ctrl_lower[] = {
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(2), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT_REP(2),
    KBD_CT(2), KBD_CT(1), KBD_CT(4), KBD_CT(1), KBD_CT_OK,
};

static const char *const k_map_upper[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    "123", ",", "Espaco", ".", "OK", ""
};

static const lv_buttonmatrix_ctrl_t k_ctrl_upper[] = {
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(2), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT_REP(2),
    KBD_CT(2), KBD_CT(1), KBD_CT(4), KBD_CT(1), KBD_CT_OK,
};

static const char *const k_map_sym[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", "\"", "\n",
    "_", "#", "%", "*", "+", "=", "?", "!", "'", LV_SYMBOL_BACKSPACE, "\n",
    "abc", ".", "Espaco", "\\", "OK", ""
};

static const lv_buttonmatrix_ctrl_t k_ctrl_sym[] = {
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT_REP(1),
    KBD_CT(2), KBD_CT(1), KBD_CT(4), KBD_CT(1), KBD_CT_OK,
};

static const char *const k_map_number[] = {
    "7", "8", "9", LV_SYMBOL_BACKSPACE, "\n",
    "4", "5", "6", "-", "\n",
    "1", "2", "3", ".", "\n",
    "00", "0", "OK", ""
};

static const lv_buttonmatrix_ctrl_t k_ctrl_number[] = {
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT_REP(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT_OK,
};

static const char *const k_map_hex_mac[] = {
    "0", "1", "2", "3", "\n",
    "4", "5", "6", "7", "\n",
    "8", "9", "A", "B", "\n",
    "C", "D", "E", "F", "\n",
    ":", LV_SYMBOL_BACKSPACE, "OK", ""
};

static const lv_buttonmatrix_ctrl_t k_ctrl_hex_mac[] = {
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT(1), KBD_CT(1), KBD_CT(1),
    KBD_CT(1), KBD_CT_REP(1), KBD_CT_OK,
};

static bool s_open = false;
static lv_obj_t *s_root = NULL;
static lv_obj_t *s_ta = NULL;
static lv_obj_t *s_btnm = NULL;
static lv_obj_t *s_btn_cancel = NULL;
static lv_obj_t *s_btn_eye = NULL;
static lv_obj_t *s_eye_lbl = NULL;
static lv_obj_t *s_preview = NULL;
static lv_obj_t *s_preview_lbl = NULL;
static char s_preview_txt[16] = {0};
static const char *const *s_active_map = NULL;
static uint8_t s_active_widths[40];
static uint32_t s_active_btn_cnt = 0U;

static void hide_touch_preview(void)
{
    s_preview_txt[0] = '\0';
    if (s_preview != NULL) {
        lv_obj_set_hidden(s_preview, true);
    }
}

static void show_touch_preview(lv_indev_t *indev)
{
    if (!s_open || s_btnm == NULL || s_preview == NULL || s_preview_lbl == NULL || indev == NULL) {
        return;
    }
    if (lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) {
        return;
    }

    uint32_t id = lv_buttonmatrix_get_selected_button(s_btnm);
    if (id == LV_BUTTONMATRIX_BUTTON_NONE) {
        hide_touch_preview();
        return;
    }
    const char *txt = lv_buttonmatrix_get_button_text(s_btnm, id);
    if (txt == NULL || txt[0] == '\0') {
        hide_touch_preview();
        return;
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    lv_point_t pt = {0, 0};
    lv_indev_get_point(indev, &pt);

    bool wide_label = ((unsigned char)txt[0] < 0x80U && strlen(txt) > 2U);
    ui_keyboard_preview_rect_t rect;
    ui_keyboard_calc_preview_rect(pt.x, pt.y, dw, dh, wide_label, &rect);

    lv_obj_set_size(s_preview, rect.w, rect.h);
    lv_obj_set_pos(s_preview, rect.x, rect.y);
    lv_obj_set_style_text_font(s_preview_lbl, wide_label ? &ui_font_12 : &ui_font_16, 0);
    if (strcmp(s_preview_txt, txt) != 0) {
        size_t n = strlen(txt);
        if (n >= sizeof(s_preview_txt)) n = sizeof(s_preview_txt) - 1U;
        memcpy(s_preview_txt, txt, n);
        s_preview_txt[n] = '\0';
        lv_label_set_text(s_preview_lbl, s_preview_txt);
    }
    lv_obj_set_hidden(s_preview, false);
    lv_obj_move_foreground(s_preview);
}

static ui_keyboard_mode_t s_mode = UI_KBD_MODE_TEXT;
static kbd_text_page_t s_page = KBD_PAGE_LOWER;
static kbd_focus_zone_t s_focus_zone = KBD_FOCUS_MATRIX;
static bool s_hid_focus_vis = false;
static bool s_allow_empty = true;
static bool s_pwd_visible = false;
static uint16_t s_max_len = UI_KBD_DEFAULT_MAX_LEN;
static ui_keyboard_cb_t s_cb = NULL;
static void *s_user_data = NULL;

static void set_top_btn_focus(lv_obj_t *btn, bool focused)
{
    if (btn == NULL) {
        return;
    }
    if (focused) {
        lv_obj_set_style_outline_width(btn, 2, 0);
        lv_obj_set_style_outline_color(btn, lv_color_make(0, 140, 255), 0);
        lv_obj_set_style_outline_pad(btn, 1, 0);
        lv_obj_set_style_outline_opa(btn, LV_OPA_COVER, 0);
    } else {
        lv_obj_set_style_outline_width(btn, 0, 0);
    }
}

static void apply_focus_visuals(void)
{
    if (!s_open) {
        return;
    }
    set_top_btn_focus(s_btn_cancel, false);
    set_top_btn_focus(s_btn_eye, false);
    if (s_btnm != NULL) {
        lv_obj_remove_state(s_btnm, LV_STATE_FOCUS_KEY);
    }

    if (!s_hid_focus_vis) {
        return;
    }
    if (s_focus_zone == KBD_FOCUS_CANCEL) {
        set_top_btn_focus(s_btn_cancel, true);
    } else if (s_focus_zone == KBD_FOCUS_EYE) {
        set_top_btn_focus(s_btn_eye, true);
    } else if (s_btnm != NULL) {
        lv_obj_add_state(s_btnm, LV_STATE_FOCUS_KEY);
        if (lv_buttonmatrix_get_selected_button(s_btnm) == LV_BUTTONMATRIX_BUTTON_NONE) {
            lv_buttonmatrix_set_selected_button(s_btnm, 0);
        }
    }
}

static void apply_matrix_map(void)
{
    if (s_btnm == NULL) {
        return;
    }
    const char *const *map = k_map_lower;
    const lv_buttonmatrix_ctrl_t *ctrl = k_ctrl_lower;

    if (s_mode == UI_KBD_MODE_NUMBER) {
        map = k_map_number;
        ctrl = k_ctrl_number;
    } else if (s_mode == UI_KBD_MODE_HEX_MAC) {
        map = k_map_hex_mac;
        ctrl = k_ctrl_hex_mac;
    } else if (s_page == KBD_PAGE_UPPER) {
        map = k_map_upper;
        ctrl = k_ctrl_upper;
    } else if (s_page == KBD_PAGE_SYM) {
        map = k_map_sym;
        ctrl = k_ctrl_sym;
    }

    uint32_t cnt = 0U;
    for (uint32_t i = 0U; map[i] != NULL && map[i][0] != '\0'; i++) {
        if (strcmp(map[i], "\n") == 0) {
            continue;
        }
        if (cnt < (uint32_t)(sizeof(s_active_widths) / sizeof(s_active_widths[0]))) {
            s_active_widths[cnt] = (uint8_t)(ctrl[cnt] & LV_BUTTONMATRIX_CTRL_WIDTH_15);
        }
        cnt++;
    }
    s_active_map = map;
    s_active_btn_cnt = cnt;

    lv_buttonmatrix_set_map(s_btnm, (const char *const *)map);
    lv_buttonmatrix_set_ctrl_map(s_btnm, ctrl);
    hide_touch_preview();
    if (s_hid_focus_vis && s_focus_zone == KBD_FOCUS_MATRIX) {
        lv_buttonmatrix_set_selected_button(s_btnm, 0);
    }
}

static void try_confirm(void)
{
    if (!s_open || s_ta == NULL) {
        return;
    }
    const char *txt = lv_textarea_get_text(s_ta);
    if (!s_allow_empty && (txt == NULL || txt[0] == '\0')) {
        return;
    }
    ui_keyboard_close(true);
}

static void insert_single_char(char ch)
{
    if (s_ta == NULL) {
        return;
    }
    if (!ui_keyboard_char_allowed(s_mode, ch)) {
        return;
    }
    lv_textarea_add_char(s_ta, (uint32_t)(unsigned char)normalize_char(s_mode, ch));
}

static void execute_matrix_key(const char *txt)
{
    if (txt == NULL || txt[0] == '\0' || s_ta == NULL) {
        return;
    }
    if (strcmp(txt, "OK") == 0) {
        try_confirm();
    } else if (strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) {
        lv_textarea_delete_char(s_ta);
    } else if (strcmp(txt, "ABC") == 0) {
        s_page = KBD_PAGE_UPPER;
        apply_matrix_map();
    } else if (strcmp(txt, "abc") == 0) {
        s_page = KBD_PAGE_LOWER;
        apply_matrix_map();
    } else if (strcmp(txt, "123") == 0) {
        s_page = KBD_PAGE_SYM;
        apply_matrix_map();
    } else if (strcmp(txt, "Espaco") == 0) {
        insert_single_char(' ');
    } else {
        for (size_t i = 0; txt[i] != '\0'; i++) {
            insert_single_char(txt[i]);
        }
    }
}

static void btnm_event_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    lv_obj_t *btnm = (lv_obj_t *)lv_event_get_target(e);
    uint32_t id = lv_buttonmatrix_get_selected_button(btnm);
    if (id == LV_BUTTONMATRIX_BUTTON_NONE) {
        return;
    }
    execute_matrix_key(lv_buttonmatrix_get_button_text(btnm, id));
}

static void btnm_touch_feedback_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_indev_t *indev = lv_event_get_indev(e);
        if (indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER || s_btnm == NULL) {
            return;
        }
        lv_point_t pt = {0, 0};
        lv_indev_get_point(indev, &pt);
        lv_area_t coords;
        lv_obj_get_coords(s_btnm, &coords);
        const int32_t pad = 2;
        int32_t grid_w = (coords.x2 - coords.x1 + 1) - (2 * pad);
        int32_t grid_h = (coords.y2 - coords.y1 + 1) - (2 * pad);
        uint32_t hit = ui_keyboard_hit_test_grid(pt.x - (coords.x1 + pad),
                                                 pt.y - (coords.y1 + pad),
                                                 grid_w,
                                                 grid_h,
                                                 s_active_map,
                                                 s_active_widths,
                                                 s_active_btn_cnt);
        uint32_t sel = (hit == UI_KBD_BTN_NONE) ? LV_BUTTONMATRIX_BUTTON_NONE : hit;
        if (lv_buttonmatrix_get_selected_button(s_btnm) != sel) {
            lv_buttonmatrix_set_selected_button(s_btnm, sel);
        }
        if (sel == LV_BUTTONMATRIX_BUTTON_NONE) {
            hide_touch_preview();
        } else {
            show_touch_preview(indev);
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_DEFOCUSED) {
        hide_touch_preview();
    }
}

static void cancel_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_keyboard_close(false);
    }
}

static void eye_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_keyboard_toggle_password_visibility();
    }
}

bool ui_keyboard_open(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data)
{
    if (opts == NULL) {
        return false;
    }
    if (s_open) {
        ui_keyboard_close(false);
    }

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    int32_t dh = (disp != NULL) ? lv_display_get_vertical_resolution(disp) : 172;
    if (dw <= 0) dw = 320;
    if (dh <= 0) dh = 172;

    s_mode = opts->mode;
    s_page = KBD_PAGE_LOWER;
    s_focus_zone = KBD_FOCUS_MATRIX;
    s_hid_focus_vis = false;
    s_allow_empty = opts->allow_empty;
    s_pwd_visible = false;
    s_max_len = (opts->max_len > 0U && opts->max_len < UI_KBD_MAX_BUF_LEN)
                    ? opts->max_len
                    : UI_KBD_DEFAULT_MAX_LEN;
    s_cb = cb;
    s_user_data = user_data;

    s_root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_root, dw, dh);
    lv_obj_align(s_root, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_make(16, 18, 24), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_radius(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_scrollable(s_root, false);

    /* Barra superior compacta: [X] + textarea + [olho se PASSWORD] */
    const int32_t bar_h = 34;
    lv_obj_t *bar = lv_obj_create(s_root);
    lv_obj_set_size(bar, dw, bar_h);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(bar, lv_color_make(24, 27, 38), 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, 4, 0);
    lv_obj_set_style_pad_ver(bar, 4, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, 4, 0);
    lv_obj_set_scrollable(bar, false);

    s_btn_cancel = lv_button_create(bar);
    lv_obj_set_size(s_btn_cancel, 28, 26);
    lv_obj_set_style_bg_color(s_btn_cancel, lv_color_make(55, 58, 76), 0);
    lv_obj_set_style_bg_color(s_btn_cancel, lv_color_make(95, 100, 128), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(s_btn_cancel, 0, 0);
    lv_obj_set_style_radius(s_btn_cancel, 6, 0);
    lv_obj_set_style_shadow_width(s_btn_cancel, 0, 0);
    lv_obj_set_style_pad_all(s_btn_cancel, 0, 0);
    lv_obj_add_event_cb(s_btn_cancel, cancel_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *xlbl = lv_label_create(s_btn_cancel);
    lv_label_set_text(xlbl, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_font(xlbl, &ui_font_12, 0);
    lv_obj_center(xlbl);

    s_ta = lv_textarea_create(bar);
    lv_obj_set_flex_grow(s_ta, 1);
    lv_obj_set_height(s_ta, 26);
    lv_textarea_set_one_line(s_ta, true);
    lv_textarea_set_max_length(s_ta, s_max_len);
    lv_textarea_set_password_mode(s_ta, (s_mode == UI_KBD_MODE_PASSWORD));
    lv_obj_set_style_bg_color(s_ta, lv_color_make(12, 14, 20), 0);
    lv_obj_set_style_border_color(s_ta, lv_color_make(60, 68, 92), 0);
    lv_obj_set_style_border_width(s_ta, 1, 0);
    lv_obj_set_style_radius(s_ta, 6, 0);
    lv_obj_set_style_pad_hor(s_ta, 6, 0);
    lv_obj_set_style_pad_ver(s_ta, 4, 0);
    lv_obj_set_style_text_font(s_ta, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_ta, lv_color_make(245, 248, 255), 0);

    const char *ph = (opts->placeholder != NULL && opts->placeholder[0] != '\0')
                         ? opts->placeholder
                         : opts->title;
    if (ph != NULL && ph[0] != '\0') {
        lv_textarea_set_placeholder_text(s_ta, ph);
    }

    if (opts->initial_text != NULL && opts->initial_text[0] != '\0') {
        char init_buf[UI_KBD_MAX_BUF_LEN];
        (void)ui_keyboard_sanitize_text(s_mode, opts->initial_text, init_buf, sizeof(init_buf), s_max_len);
        lv_textarea_set_text(s_ta, init_buf);
    }

    if (s_mode == UI_KBD_MODE_PASSWORD) {
        s_btn_eye = lv_button_create(bar);
        lv_obj_set_size(s_btn_eye, 28, 26);
        lv_obj_set_style_bg_color(s_btn_eye, lv_color_make(45, 52, 70), 0);
        lv_obj_set_style_bg_color(s_btn_eye, lv_color_make(75, 92, 125), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(s_btn_eye, 0, 0);
        lv_obj_set_style_radius(s_btn_eye, 6, 0);
        lv_obj_set_style_shadow_width(s_btn_eye, 0, 0);
        lv_obj_set_style_pad_all(s_btn_eye, 0, 0);
        lv_obj_add_event_cb(s_btn_eye, eye_btn_cb, LV_EVENT_CLICKED, NULL);
        s_eye_lbl = lv_label_create(s_btn_eye);
        lv_label_set_text(s_eye_lbl, LV_SYMBOL_EYE_CLOSE);
        lv_obj_set_style_text_font(s_eye_lbl, &ui_font_12, 0);
        lv_obj_center(s_eye_lbl);
    } else {
        s_btn_eye = NULL;
        s_eye_lbl = NULL;
    }

    /* Matriz de teclas */
    s_btnm = lv_buttonmatrix_create(s_root);
    lv_obj_set_size(s_btnm, dw - 4, dh - bar_h - 4);
    lv_obj_align(s_btnm, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_bg_color(s_btnm, lv_color_make(16, 18, 24), 0);
    lv_obj_set_style_border_width(s_btnm, 0, 0);
    lv_obj_set_style_pad_all(s_btnm, 2, 0);
    lv_obj_set_style_pad_row(s_btnm, 3, 0);
    lv_obj_set_style_pad_column(s_btnm, 3, 0);

    lv_obj_set_style_bg_color(s_btnm, lv_color_make(40, 44, 58), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_btnm, lv_color_make(240, 244, 252), LV_PART_ITEMS);
    lv_obj_set_style_text_font(s_btnm,
                               (s_mode == UI_KBD_MODE_NUMBER || s_mode == UI_KBD_MODE_HEX_MAC)
                                   ? &ui_font_16
                                   : &ui_font_12,
                               LV_PART_ITEMS);
    lv_obj_set_style_radius(s_btnm, 5, LV_PART_ITEMS);
    lv_obj_set_style_border_width(s_btnm, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(s_btnm, lv_color_make(58, 64, 84), LV_PART_ITEMS);

    /* Tecla OK (marcada com CHECKED sem CHECKABLE) em verde */
    lv_obj_set_style_bg_color(s_btnm, lv_color_make(0, 155, 78), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));
    lv_obj_set_style_border_color(s_btnm, lv_color_make(0, 190, 96), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));
    lv_obj_set_style_text_color(s_btnm, lv_color_make(255, 255, 255), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));

    /* Destaque forte ao tocar na tecla */
    lv_obj_set_style_bg_color(s_btnm, lv_color_make(0, 130, 235), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
    lv_obj_set_style_border_color(s_btnm, lv_color_make(120, 210, 255), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
    lv_obj_set_style_border_width(s_btnm, 2, (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
    lv_obj_set_style_text_color(s_btnm, lv_color_make(255, 255, 255), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
    lv_obj_set_style_bg_color(s_btnm, lv_color_make(0, 205, 105), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED | LV_STATE_PRESSED));
    lv_obj_set_style_border_color(s_btnm, lv_color_make(150, 255, 195), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED | LV_STATE_PRESSED));
    lv_obj_set_style_border_width(s_btnm, 2, (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED | LV_STATE_PRESSED));

    /* Contorno azul de foco HID na tecla selecionada */
    lv_obj_set_style_outline_width(s_btnm, 2, (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_FOCUS_KEY));
    lv_obj_set_style_outline_color(s_btnm, lv_color_make(0, 140, 255), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_FOCUS_KEY));
    lv_obj_set_style_outline_pad(s_btnm, 0, (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_FOCUS_KEY));

    lv_obj_add_event_cb(s_btnm, btnm_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_btnm, btnm_touch_feedback_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_btnm, btnm_touch_feedback_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_btnm, btnm_touch_feedback_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_btnm, btnm_touch_feedback_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(s_btnm, btnm_touch_feedback_cb, LV_EVENT_DEFOCUSED, NULL);

    /* Bolha flutuante de preview ampliado acima do dedo ao tocar */
    s_preview = lv_obj_create(s_root);
    lv_obj_set_size(s_preview, 38, 34);
    lv_obj_set_style_bg_color(s_preview, lv_color_make(24, 42, 74), 0);
    lv_obj_set_style_bg_opa(s_preview, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_preview, lv_color_make(0, 175, 255), 0);
    lv_obj_set_style_border_width(s_preview, 2, 0);
    lv_obj_set_style_radius(s_preview, 8, 0);
    lv_obj_set_style_pad_all(s_preview, 0, 0);
    lv_obj_set_style_shadow_width(s_preview, 8, 0);
    lv_obj_set_style_shadow_opa(s_preview, LV_OPA_60, 0);
    lv_obj_set_style_shadow_color(s_preview, lv_color_make(0, 0, 0), 0);
    lv_obj_set_clickable(s_preview, false);
    lv_obj_set_scrollable(s_preview, false);
    lv_obj_set_hidden(s_preview, true);

    s_preview_lbl = lv_label_create(s_preview);
    lv_label_set_text(s_preview_lbl, "");
    lv_obj_set_style_text_color(s_preview_lbl, lv_color_make(255, 255, 255), 0);
    lv_obj_set_style_text_font(s_preview_lbl, &ui_font_16, 0);
    lv_obj_center(s_preview_lbl);
    s_preview_txt[0] = '\0';

    s_open = true;
    apply_matrix_map();
    return true;
}

void ui_keyboard_close(bool confirmed)
{
    if (!s_open) {
        return;
    }

    char result[UI_KBD_MAX_BUF_LEN];
    result[0] = '\0';
    if (s_ta != NULL) {
        const char *txt = lv_textarea_get_text(s_ta);
        if (txt != NULL) {
            size_t len = strlen(txt);
            if (len >= sizeof(result)) {
                len = sizeof(result) - 1U;
            }
            memcpy(result, txt, len);
            result[len] = '\0';
        }
    }

    ui_keyboard_cb_t cb = s_cb;
    void *ud = s_user_data;
    lv_obj_t *root = s_root;

    s_open = false;
    s_root = NULL;
    s_ta = NULL;
    s_btnm = NULL;
    s_btn_cancel = NULL;
    s_btn_eye = NULL;
    s_eye_lbl = NULL;
    s_preview = NULL;
    s_preview_lbl = NULL;
    s_preview_txt[0] = '\0';
    s_active_map = NULL;
    s_active_btn_cnt = 0U;
    s_cb = NULL;
    s_user_data = NULL;
    s_hid_focus_vis = false;
    s_focus_zone = KBD_FOCUS_MATRIX;

    if (root != NULL) {
        lv_obj_delete(root);
    }

    if (cb != NULL) {
        cb(confirmed, result, ud);
    }
}

bool ui_keyboard_is_open(void)
{
    return s_open;
}

const char *ui_keyboard_get_text(void)
{
    if (!s_open || s_ta == NULL) {
        return "";
    }
    const char *txt = lv_textarea_get_text(s_ta);
    return (txt != NULL) ? txt : "";
}

bool ui_keyboard_is_password_visible(void)
{
    return s_pwd_visible;
}

void ui_keyboard_toggle_password_visibility(void)
{
    if (!s_open || s_mode != UI_KBD_MODE_PASSWORD || s_ta == NULL) {
        return;
    }
    s_pwd_visible = !s_pwd_visible;
    lv_textarea_set_password_mode(s_ta, !s_pwd_visible);
    if (s_eye_lbl != NULL) {
        lv_label_set_text(s_eye_lbl, s_pwd_visible ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
    }
}

bool ui_keyboard_is_preview_visible(void)
{
    if (!s_open || s_preview == NULL) {
        return false;
    }
    return !lv_obj_is_hidden(s_preview);
}

const char *ui_keyboard_get_preview_text(void)
{
    if (!ui_keyboard_is_preview_visible()) {
        return "";
    }
    return s_preview_txt;
}

void ui_keyboard_on_touch_activity(void)
{
    if (!s_open || !s_hid_focus_vis) {
        return;
    }
    s_hid_focus_vis = false;
    apply_focus_visuals();
}

bool ui_keyboard_handle_hid_event(const hid_event_t *ev)
{
    if (!s_open || ev == NULL || !ev->pressed) {
        return false;
    }

    if (ev->action == HID_ACTION_TEXT_CHAR) {
        char ch = ev->text_char;
        if (ch == (char)0x1B) {
            ui_keyboard_close(false);
        } else if (ch == '\n' || ch == '\r') {
            try_confirm();
        } else if (ch == '\b') {
            if (s_ta != NULL) {
                lv_textarea_delete_char(s_ta);
            }
        } else {
            insert_single_char(ch);
        }
        return true;
    }

    if (ev->action == HID_ACTION_BACK) {
        ui_keyboard_close(false);
        return true;
    }

    if (ev->action == HID_ACTION_ENTER) {
        if (ev->source == HID_SRC_KEYBOARD) {
            try_confirm();
            return true;
        }
        if (!s_hid_focus_vis) {
            s_hid_focus_vis = true;
            s_focus_zone = KBD_FOCUS_MATRIX;
            apply_focus_visuals();
            return true;
        }
        if (s_focus_zone == KBD_FOCUS_CANCEL) {
            ui_keyboard_close(false);
        } else if (s_focus_zone == KBD_FOCUS_EYE) {
            ui_keyboard_toggle_password_visibility();
        } else if (s_btnm != NULL) {
            uint32_t sel = lv_buttonmatrix_get_selected_button(s_btnm);
            if (sel == LV_BUTTONMATRIX_BUTTON_NONE) {
                sel = 0;
                lv_buttonmatrix_set_selected_button(s_btnm, sel);
            }
            execute_matrix_key(lv_buttonmatrix_get_button_text(s_btnm, sel));
        }
        return true;
    }

    if (ev->action == HID_ACTION_UP || ev->action == HID_ACTION_DOWN ||
        ev->action == HID_ACTION_LEFT || ev->action == HID_ACTION_RIGHT) {
        if (!s_hid_focus_vis) {
            s_hid_focus_vis = true;
            s_focus_zone = KBD_FOCUS_MATRIX;
            if (s_btnm != NULL) {
                lv_buttonmatrix_set_selected_button(s_btnm, 0);
            }
            apply_focus_visuals();
            return true;
        }

        if (s_focus_zone != KBD_FOCUS_MATRIX) {
            if (ev->action == HID_ACTION_DOWN) {
                s_focus_zone = KBD_FOCUS_MATRIX;
                if (s_btnm != NULL) {
                    lv_buttonmatrix_set_selected_button(s_btnm, 0);
                }
                apply_focus_visuals();
            } else if ((ev->action == HID_ACTION_LEFT || ev->action == HID_ACTION_RIGHT) &&
                       s_btn_eye != NULL) {
                s_focus_zone = (s_focus_zone == KBD_FOCUS_CANCEL) ? KBD_FOCUS_EYE : KBD_FOCUS_CANCEL;
                apply_focus_visuals();
            }
            return true;
        }

        if (s_btnm == NULL) {
            return true;
        }
        uint32_t key = LV_KEY_RIGHT;
        if (ev->action == HID_ACTION_UP) key = LV_KEY_UP;
        else if (ev->action == HID_ACTION_DOWN) key = LV_KEY_DOWN;
        else if (ev->action == HID_ACTION_LEFT) key = LV_KEY_LEFT;

        uint32_t before = lv_buttonmatrix_get_selected_button(s_btnm);
        (void)lv_obj_send_event(s_btnm, LV_EVENT_KEY, &key);
        uint32_t after = lv_buttonmatrix_get_selected_button(s_btnm);

        if (ev->action == HID_ACTION_UP && after == before) {
            s_focus_zone = KBD_FOCUS_CANCEL;
            apply_focus_visuals();
        }
        return true;
    }

    return true;
}

#else
bool ui_keyboard_open(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data)
{
    (void)opts; (void)cb; (void)user_data;
    return false;
}
void ui_keyboard_close(bool confirmed) { (void)confirmed; }
bool ui_keyboard_is_open(void) { return false; }
bool ui_keyboard_handle_hid_event(const hid_event_t *ev) { (void)ev; return false; }
void ui_keyboard_on_touch_activity(void) {}
const char *ui_keyboard_get_text(void) { return ""; }
bool ui_keyboard_is_password_visible(void) { return false; }
void ui_keyboard_toggle_password_visibility(void) {}
bool ui_keyboard_is_preview_visible(void) { return false; }
const char *ui_keyboard_get_preview_text(void) { return ""; }
#endif
