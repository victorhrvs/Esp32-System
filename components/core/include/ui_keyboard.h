#ifndef UI_KEYBOARD_H
#define UI_KEYBOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hid_input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_KBD_MODE_TEXT = 0,
    UI_KBD_MODE_PASSWORD,
    UI_KBD_MODE_NUMBER,
    UI_KBD_MODE_HEX_MAC,
} ui_keyboard_mode_t;

typedef struct {
    const char *title;
    const char *initial_text;
    const char *placeholder;
    ui_keyboard_mode_t mode;
    uint16_t max_len; /* 0 -> default 64 */
    bool allow_empty;
} ui_keyboard_opts_t;

#define UI_KBD_BTN_NONE 0xFFFFU

typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} ui_keyboard_preview_rect_t;

typedef void (*ui_keyboard_cb_t)(bool confirmed, const char *text, void *user_data);

/* Funcoes puras testaveis em host/Unity */
bool ui_keyboard_needs_landscape(ui_keyboard_mode_t mode);
bool ui_keyboard_char_allowed(ui_keyboard_mode_t mode, char ch);
size_t ui_keyboard_sanitize_text(ui_keyboard_mode_t mode,
                                 const char *in,
                                 char *out,
                                 size_t out_cap,
                                 uint16_t max_len);
void ui_keyboard_calc_preview_rect(int32_t touch_x,
                                   int32_t touch_y,
                                   int32_t disp_w,
                                   int32_t disp_h,
                                   bool wide_label,
                                   ui_keyboard_preview_rect_t *out);
uint32_t ui_keyboard_hit_test_grid(int32_t rel_x,
                                   int32_t rel_y,
                                   int32_t grid_w,
                                   int32_t grid_h,
                                   const char *const *map,
                                   const uint8_t *widths,
                                   uint32_t btn_cnt);

/* API visual (LVGL) - criada sob demanda em lv_layer_top() e destruida no close */
bool ui_keyboard_open(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data);
void ui_keyboard_close(bool confirmed);
bool ui_keyboard_is_open(void);
bool ui_keyboard_handle_hid_event(const hid_event_t *ev);
void ui_keyboard_on_touch_activity(void);
const char *ui_keyboard_get_text(void);
bool ui_keyboard_is_password_visible(void);
void ui_keyboard_toggle_password_visibility(void);
bool ui_keyboard_is_preview_visible(void);
const char *ui_keyboard_get_preview_text(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_KEYBOARD_H */
