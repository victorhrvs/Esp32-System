#ifndef HID_INPUT_H
#define HID_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HID_STICK_DEADZONE    350
#define HID_STICK_HYSTERESIS  220
#define HID_STICK_DELAY_MS    380U
#define HID_STICK_REPEAT_MS   130U

#define HID_FOCUS_ROW_TOLERANCE_PX 10

typedef enum {
    HID_SRC_TOUCH = 0,
    HID_SRC_KEYBOARD,
    HID_SRC_MOUSE,
    HID_SRC_GAMEPAD,
} hid_source_t;

typedef enum {
    HID_ACTION_NONE = 0,
    HID_ACTION_UP,
    HID_ACTION_DOWN,
    HID_ACTION_LEFT,
    HID_ACTION_RIGHT,
    HID_ACTION_ENTER,
    HID_ACTION_BACK,
    HID_ACTION_PAGE_PREV,
    HID_ACTION_PAGE_NEXT,
    HID_ACTION_HOME,
    HID_ACTION_ACTION_A, /* East (Right: B / Circle) */
    HID_ACTION_ACTION_B, /* North (Top: Y / Triangle) */
    HID_ACTION_TEXT_CHAR,
} hid_action_t;

typedef struct {
    hid_action_t action;
    hid_source_t source;
    bool pressed;
    bool is_repeat;
    int16_t axis_x;
    int16_t axis_y;
    char text_char;
    uint32_t timestamp_ms;
} hid_event_t;

typedef struct {
    int16_t dx;
    int16_t dy;
    int8_t wheel;
    uint8_t buttons; /* bit0=left, bit1=right, bit2=middle */
} hid_mouse_state_t;

typedef enum {
    HID_BACK_NONE = 0,
    HID_BACK_CLOSE_MODAL,
    HID_BACK_EXIT_SLIDER_EDIT,
    HID_BACK_POP_SUBSCREEN,
    HID_BACK_PREV_PAGE,
    HID_BACK_OPEN_EXIT_CONFIRM,
    HID_BACK_CANCEL_EXIT_CONFIRM,
} hid_back_outcome_t;

typedef struct {
    bool has_modal;
    bool editing_slider;
    bool ota_busy;
    int sub_depth;
    bool app_active;
    int current_col;
    int exit_confirm_col;
    int first_app_col;
} hid_back_context_t;

typedef struct {
    hid_action_t active_dir;
    uint32_t last_emit_ms;
    bool repeat_started;
} hid_stick_nav_t;

hid_back_outcome_t hid_resolve_back_action(const hid_back_context_t *ctx);

typedef struct {
    uintptr_t scroll_group_id;
    int32_t group_y;
    int32_t group_x;
    int32_t cy;
    int32_t cx;
    bool clickable;
    void *user_ptr;
} hid_focus_item_t;

typedef enum {
    HID_FOCUS_MOVE_NONE = 0,
    HID_FOCUS_MOVE_TO,
    HID_FOCUS_MOVE_EDGE_LEFT,
    HID_FOCUS_MOVE_EDGE_RIGHT,
} hid_focus_move_kind_t;

typedef struct {
    hid_focus_move_kind_t kind;
    int target_index;
} hid_focus_move_t;

void hid_focus_sort_items(hid_focus_item_t *items, int count);
hid_focus_move_t hid_focus_step(const hid_focus_item_t *sorted_items,
                                int count,
                                int cur_idx,
                                hid_action_t dir);

void hid_stick_nav_reset(hid_stick_nav_t *nav);
hid_action_t hid_stick_nav_step(hid_stick_nav_t *nav,
                                int16_t axis_x,
                                int16_t axis_y,
                                bool dpad_up,
                                bool dpad_down,
                                bool dpad_left,
                                bool dpad_right,
                                uint32_t now_ms,
                                bool *out_is_repeat);

/* Boot-protocol HID report parsers */
int hid_kbd_parse_report(const uint8_t *data,
                         size_t len,
                         const uint8_t *prev_keys,
                         size_t prev_len,
                         hid_action_t *out_actions,
                         int max_actions,
                         uint8_t *out_keys,
                         size_t out_keys_cap);

int hid_kbd_parse_chars(const uint8_t *data,
                        size_t len,
                        const uint8_t *prev_keys,
                        size_t prev_len,
                        char *out_chars,
                        int max_chars);

bool hid_mouse_parse_report(const uint8_t *data, size_t len, hid_mouse_state_t *out_state);

bool hid_gamepad_parse_report(const uint8_t *data,
                              size_t len,
                              uint16_t *out_buttons,
                              int16_t *out_axis_x,
                              int16_t *out_axis_y,
                              bool *out_up,
                              bool *out_down,
                              bool *out_left,
                              bool *out_right);

#ifdef __cplusplus
}
#endif

#endif /* HID_INPUT_H */
