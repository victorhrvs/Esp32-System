#include "hid_input.h"

#include <stdlib.h>
#include <string.h>

hid_back_outcome_t hid_resolve_back_action(const hid_back_context_t *ctx)
{
    if (ctx == NULL) {
        return HID_BACK_NONE;
    }
    if (ctx->has_modal) {
        return HID_BACK_CLOSE_MODAL;
    }
    if (ctx->editing_slider) {
        return HID_BACK_EXIT_SLIDER_EDIT;
    }
    if (ctx->ota_busy) {
        return HID_BACK_NONE;
    }
    if (ctx->sub_depth > 0) {
        return HID_BACK_POP_SUBSCREEN;
    }
    if (ctx->app_active) {
        if (ctx->current_col == ctx->exit_confirm_col) {
            return HID_BACK_CANCEL_EXIT_CONFIRM;
        }
        if (ctx->current_col == ctx->first_app_col) {
            return HID_BACK_OPEN_EXIT_CONFIRM;
        }
        if (ctx->current_col > ctx->first_app_col) {
            return HID_BACK_PREV_PAGE;
        }
    }
    if (ctx->current_col > 0) {
        return HID_BACK_PREV_PAGE;
    }
    return HID_BACK_NONE;
}

void hid_stick_nav_reset(hid_stick_nav_t *nav)
{
    if (nav == NULL) {
        return;
    }
    nav->active_dir = HID_ACTION_NONE;
    nav->last_emit_ms = 0U;
    nav->repeat_started = false;
}

static hid_action_t pick_direction(int16_t axis_x,
                                   int16_t axis_y,
                                   bool dpad_up,
                                   bool dpad_down,
                                   bool dpad_left,
                                   bool dpad_right,
                                   int threshold)
{
    if (dpad_up) {
        return HID_ACTION_UP;
    }
    if (dpad_down) {
        return HID_ACTION_DOWN;
    }
    if (dpad_left) {
        return HID_ACTION_LEFT;
    }
    if (dpad_right) {
        return HID_ACTION_RIGHT;
    }

    int ax = abs((int)axis_x);
    int ay = abs((int)axis_y);
    if (ax < threshold && ay < threshold) {
        return HID_ACTION_NONE;
    }
    if (ax >= ay) {
        return (axis_x > 0) ? HID_ACTION_RIGHT : HID_ACTION_LEFT;
    }
    return (axis_y > 0) ? HID_ACTION_DOWN : HID_ACTION_UP;
}

hid_action_t hid_stick_nav_step(hid_stick_nav_t *nav,
                                int16_t axis_x,
                                int16_t axis_y,
                                bool dpad_up,
                                bool dpad_down,
                                bool dpad_left,
                                bool dpad_right,
                                uint32_t now_ms,
                                bool *out_is_repeat)
{
    if (out_is_repeat != NULL) {
        *out_is_repeat = false;
    }
    if (nav == NULL) {
        return HID_ACTION_NONE;
    }

    int thresh = (nav->active_dir == HID_ACTION_NONE) ? HID_STICK_DEADZONE : HID_STICK_HYSTERESIS;
    hid_action_t dir = pick_direction(axis_x, axis_y, dpad_up, dpad_down, dpad_left, dpad_right, thresh);

    if (dir == HID_ACTION_NONE) {
        hid_stick_nav_reset(nav);
        return HID_ACTION_NONE;
    }

    if (dir != nav->active_dir) {
        nav->active_dir = dir;
        nav->last_emit_ms = now_ms;
        nav->repeat_started = false;
        return dir;
    }

    uint32_t elapsed = now_ms - nav->last_emit_ms;
    uint32_t wait_ms = nav->repeat_started ? HID_STICK_REPEAT_MS : HID_STICK_DELAY_MS;
    if (elapsed >= wait_ms) {
        nav->last_emit_ms = now_ms;
        nav->repeat_started = true;
        if (out_is_repeat != NULL) {
            *out_is_repeat = true;
        }
        return dir;
    }

    return HID_ACTION_NONE;
}

static hid_action_t kbd_usage_to_action(uint8_t usage)
{
    switch (usage) {
        case 0x52: return HID_ACTION_UP;
        case 0x51: return HID_ACTION_DOWN;
        case 0x50: return HID_ACTION_LEFT;
        case 0x4F: return HID_ACTION_RIGHT;
        case 0x28: /* Enter */
        case 0x58: /* Keypad Enter */
        case 0x2C: /* Space */
            return HID_ACTION_ENTER;
        case 0x29: /* Escape */
            return HID_ACTION_BACK;
        case 0x4B: /* Page Up */
            return HID_ACTION_PAGE_PREV;
        case 0x4E: /* Page Down */
            return HID_ACTION_PAGE_NEXT;
        case 0x0B: /* H */
        case 0x4A: /* Home */
            return HID_ACTION_HOME;
        default:
            return HID_ACTION_NONE;
    }
}

static bool key_in_list(uint8_t key, const uint8_t *list, size_t len)
{
    if (list == NULL) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (list[i] == key) {
            return true;
        }
    }
    return false;
}

int hid_kbd_parse_report(const uint8_t *data,
                         size_t len,
                         const uint8_t *prev_keys,
                         size_t prev_len,
                         hid_action_t *out_actions,
                         int max_actions,
                         uint8_t *out_keys,
                         size_t out_keys_cap)
{
    if (data == NULL || len < 3) {
        return 0;
    }

    /* Support both standard 8-byte boot keyboard report [mod, rsv, k0..k5]
     * and raw 6-key payload starting at byte 2 when len >= 3. */
    size_t key_offset = (len >= 8) ? 2U : 2U;
    size_t key_count = len - key_offset;
    if (key_count > 6U) {
        key_count = 6U;
    }

    if (out_keys != NULL && out_keys_cap > 0) {
        memset(out_keys, 0, out_keys_cap);
        size_t copy_n = key_count < out_keys_cap ? key_count : out_keys_cap;
        memcpy(out_keys, &data[key_offset], copy_n);
    }

    if (out_actions == NULL || max_actions <= 0) {
        return 0;
    }

    int emitted = 0;
    for (size_t i = 0; i < key_count && emitted < max_actions; i++) {
        uint8_t usage = data[key_offset + i];
        if (usage == 0 || usage == 0x01 /* rollover */) {
            continue;
        }
        if (key_in_list(usage, prev_keys, prev_len)) {
            continue;
        }
        hid_action_t act = kbd_usage_to_action(usage);
        if (act != HID_ACTION_NONE) {
            out_actions[emitted++] = act;
        }
    }
    return emitted;
}

static char kbd_usage_to_ascii(uint8_t usage, bool shift)
{
    if (usage >= 0x04U && usage <= 0x1DU) {
        return (char)((shift ? 'A' : 'a') + (usage - 0x04U));
    }
    if (usage >= 0x1EU && usage <= 0x27U) {
        static const char k_unshifted[] = "1234567890";
        static const char k_shifted[]   = "!@#$%^&*()";
        return shift ? k_shifted[usage - 0x1EU] : k_unshifted[usage - 0x1EU];
    }
    switch (usage) {
        case 0x28U: /* Enter */
        case 0x58U: /* Keypad Enter */
            return '\n';
        case 0x29U: /* Escape */
            return (char)0x1B;
        case 0x2AU: /* Backspace */
            return '\b';
        case 0x2CU: /* Space */
            return ' ';
        case 0x2DU: return shift ? '_' : '-';
        case 0x2EU: return shift ? '+' : '=';
        case 0x2FU: return shift ? '{' : '[';
        case 0x30U: return shift ? '}' : ']';
        case 0x31U: return shift ? '|' : '\\';
        case 0x32U: return shift ? '~' : '#';
        case 0x33U: return shift ? ':' : ';';
        case 0x34U: return shift ? '"' : '\'';
        case 0x35U: return shift ? '~' : '`';
        case 0x36U: return shift ? '<' : ',';
        case 0x37U: return shift ? '>' : '.';
        case 0x38U: return shift ? '?' : '/';
        /* Keypad */
        case 0x54U: return '/';
        case 0x55U: return '*';
        case 0x56U: return '-';
        case 0x57U: return '+';
        case 0x62U: return '0';
        case 0x63U: return '.';
        default:
            break;
    }
    if (usage >= 0x59U && usage <= 0x61U) {
        return (char)('1' + (usage - 0x59U));
    }
    return '\0';
}

int hid_kbd_parse_chars(const uint8_t *data,
                        size_t len,
                        const uint8_t *prev_keys,
                        size_t prev_len,
                        char *out_chars,
                        int max_chars)
{
    if (data == NULL || len < 3U || out_chars == NULL || max_chars <= 0) {
        return 0;
    }

    bool shift = (data[0] & 0x22U) != 0U; /* Left Shift (0x02) or Right Shift (0x20) */
    size_t key_offset = 2U;
    size_t key_count = len - key_offset;
    if (key_count > 6U) {
        key_count = 6U;
    }

    int emitted = 0;
    for (size_t i = 0; i < key_count && emitted < max_chars; i++) {
        uint8_t usage = data[key_offset + i];
        if (usage <= 0x03U) {
            continue;
        }
        if (key_in_list(usage, prev_keys, prev_len)) {
            continue;
        }
        char ch = kbd_usage_to_ascii(usage, shift);
        if (ch != '\0') {
            out_chars[emitted++] = ch;
        }
    }
    return emitted;
}

bool hid_mouse_parse_report(const uint8_t *data, size_t len, hid_mouse_state_t *out_state)
{
    if (data == NULL || out_state == NULL || len < 3) {
        return false;
    }
    out_state->buttons = (uint8_t)(data[0] & 0x07U);
    out_state->dx = (int16_t)(int8_t)data[1];
    out_state->dy = (int16_t)(int8_t)data[2];
    out_state->wheel = (len >= 4) ? (int8_t)data[3] : 0;
    return true;
}

bool hid_gamepad_parse_report(const uint8_t *data,
                              size_t len,
                              uint16_t *out_buttons,
                              int16_t *out_axis_x,
                              int16_t *out_axis_y,
                              bool *out_up,
                              bool *out_down,
                              bool *out_left,
                              bool *out_right)
{
    if (data == NULL || len < 4) {
        return false;
    }

    /* Generic compact BLE gamepad report layout:
     * byte 0: left stick X (int8 -127..127)
     * byte 1: left stick Y (int8 -127..127)
     * byte 2: hat/dpad (0..7 or 0x0F neutral) in low nibble
     * byte 3..4: buttons bitmask (optional high byte if len >= 5)
     */
    int16_t ax = (int16_t)(((int)(int8_t)data[0] * 1000) / 127);
    int16_t ay = (int16_t)(((int)(int8_t)data[1] * 1000) / 127);
    if (ax > 1000) ax = 1000;
    if (ax < -1000) ax = -1000;
    if (ay > 1000) ay = 1000;
    if (ay < -1000) ay = -1000;

    uint8_t hat = (uint8_t)(data[2] & 0x0FU);
    bool up = (hat == 0 || hat == 1 || hat == 7);
    bool right = (hat == 1 || hat == 2 || hat == 3);
    bool down = (hat == 3 || hat == 4 || hat == 5);
    bool left = (hat == 5 || hat == 6 || hat == 7);

    uint16_t btns = data[3];
    if (len >= 5) {
        btns |= (uint16_t)((uint16_t)data[4] << 8);
    }

    if (out_buttons != NULL) *out_buttons = btns;
    if (out_axis_x != NULL) *out_axis_x = ax;
    if (out_axis_y != NULL) *out_axis_y = ay;
    if (out_up != NULL) *out_up = up;
    if (out_down != NULL) *out_down = down;
    if (out_left != NULL) *out_left = left;
    if (out_right != NULL) *out_right = right;
    return true;
}

static int32_t abs_diff_i32(int32_t a, int32_t b)
{
    return (a >= b) ? (a - b) : (b - a);
}

static bool focus_item_less_pass1(const hid_focus_item_t *a, const hid_focus_item_t *b)
{
    if (a->group_y != b->group_y) return a->group_y < b->group_y;
    if (a->group_x != b->group_x) return a->group_x < b->group_x;
    if (a->scroll_group_id != b->scroll_group_id) return a->scroll_group_id < b->scroll_group_id;
    if (a->cy != b->cy) return a->cy < b->cy;
    return a->cx < b->cx;
}

static bool items_in_same_visual_row(const hid_focus_item_t *anchor, const hid_focus_item_t *cand)
{
    return (anchor->scroll_group_id == cand->scroll_group_id) &&
           (abs_diff_i32(cand->cy, anchor->cy) <= HID_FOCUS_ROW_TOLERANCE_PX);
}

void hid_focus_sort_items(hid_focus_item_t *items, int count)
{
    if (items == NULL || count <= 1) {
        return;
    }

    /* Pass 1: stable insertion sort by (group_y, group_x, scroll_group_id, cy, cx) */
    for (int i = 1; i < count; i++) {
        hid_focus_item_t key = items[i];
        int j = i - 1;
        while (j >= 0 && focus_item_less_pass1(&key, &items[j])) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }

    /* Pass 2: sort items within each visual row left-to-right by cx */
    int row_start = 0;
    while (row_start < count) {
        int row_end = row_start + 1;
        while (row_end < count && items_in_same_visual_row(&items[row_start], &items[row_end])) {
            row_end++;
        }
        for (int i = row_start + 1; i < row_end; i++) {
            hid_focus_item_t key = items[i];
            int j = i - 1;
            while (j >= row_start && key.cx < items[j].cx) {
                items[j + 1] = items[j];
                j--;
            }
            items[j + 1] = key;
        }
        row_start = row_end;
    }
}

static void find_row_bounds_for_index(const hid_focus_item_t *sorted_items,
                                      int count,
                                      int idx,
                                      int *out_start,
                                      int *out_end)
{
    int rs = 0;
    while (rs < count) {
        int re = rs + 1;
        while (re < count && items_in_same_visual_row(&sorted_items[rs], &sorted_items[re])) {
            re++;
        }
        if (idx >= rs && idx < re) {
            *out_start = rs;
            *out_end = re;
            return;
        }
        rs = re;
    }
    *out_start = 0;
    *out_end = 0;
}

static int pick_closest_x_in_range(const hid_focus_item_t *sorted_items,
                                   int start,
                                   int end,
                                   int32_t target_cx)
{
    int best = start;
    int32_t best_dist = abs_diff_i32(sorted_items[start].cx, target_cx);
    for (int i = start + 1; i < end; i++) {
        int32_t d = abs_diff_i32(sorted_items[i].cx, target_cx);
        if (d < best_dist) {
            best_dist = d;
            best = i;
        }
    }
    return best;
}

hid_focus_move_t hid_focus_step(const hid_focus_item_t *sorted_items,
                                int count,
                                int cur_idx,
                                hid_action_t dir)
{
    hid_focus_move_t mv = { .kind = HID_FOCUS_MOVE_NONE, .target_index = -1 };
    if (sorted_items == NULL || count <= 0) {
        if (dir == HID_ACTION_LEFT) {
            mv.kind = HID_FOCUS_MOVE_EDGE_LEFT;
        } else if (dir == HID_ACTION_RIGHT) {
            mv.kind = HID_FOCUS_MOVE_EDGE_RIGHT;
        }
        return mv;
    }

    if (cur_idx < 0 || cur_idx >= count) {
        mv.kind = HID_FOCUS_MOVE_TO;
        mv.target_index = (dir == HID_ACTION_UP) ? (count - 1) : 0;
        return mv;
    }

    int rs = 0;
    int re = 0;
    find_row_bounds_for_index(sorted_items, count, cur_idx, &rs, &re);

    if (dir == HID_ACTION_LEFT) {
        if (cur_idx > rs) {
            mv.kind = HID_FOCUS_MOVE_TO;
            mv.target_index = cur_idx - 1;
        } else {
            mv.kind = HID_FOCUS_MOVE_EDGE_LEFT;
        }
        return mv;
    }

    if (dir == HID_ACTION_RIGHT) {
        if ((cur_idx + 1) < re) {
            mv.kind = HID_FOCUS_MOVE_TO;
            mv.target_index = cur_idx + 1;
        } else {
            mv.kind = HID_FOCUS_MOVE_EDGE_RIGHT;
        }
        return mv;
    }

    if (dir == HID_ACTION_UP) {
        if (rs == 0) {
            return mv; /* Stop at top (no wraparound) */
        }
        int prev_rs = 0;
        int prev_re = 0;
        find_row_bounds_for_index(sorted_items, count, rs - 1, &prev_rs, &prev_re);
        mv.kind = HID_FOCUS_MOVE_TO;
        mv.target_index = pick_closest_x_in_range(sorted_items, prev_rs, prev_re, sorted_items[cur_idx].cx);
        return mv;
    }

    if (dir == HID_ACTION_DOWN) {
        if (re >= count) {
            return mv; /* Stop at bottom (no wraparound) */
        }
        int next_rs = re;
        int next_re = re + 1;
        while (next_re < count && items_in_same_visual_row(&sorted_items[next_rs], &sorted_items[next_re])) {
            next_re++;
        }
        mv.kind = HID_FOCUS_MOVE_TO;
        mv.target_index = pick_closest_x_in_range(sorted_items, next_rs, next_re, sorted_items[cur_idx].cx);
        return mv;
    }

    return mv;
}
