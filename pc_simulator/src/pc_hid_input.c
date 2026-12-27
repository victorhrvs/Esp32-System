#include "pc_hid_input.h"

#include <mmsystem.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "hid_input.h"
#include "pc_display.h"
#include "pc_mocks.h"
#include "pc_ble_bridge.h"
#include "shell_ui.h"

/* Minimal XInput structures to avoid external header/DLL coupling */
typedef struct {
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} PC_XINPUT_GAMEPAD;

typedef struct {
    DWORD dwPacketNumber;
    PC_XINPUT_GAMEPAD Gamepad;
} PC_XINPUT_STATE;

typedef DWORD (WINAPI *xinput_get_state_fn_t)(DWORD dwUserIndex, PC_XINPUT_STATE *pState);

#define PC_XINPUT_DPAD_UP     0x0001
#define PC_XINPUT_DPAD_DOWN   0x0002
#define PC_XINPUT_DPAD_LEFT   0x0004
#define PC_XINPUT_DPAD_RIGHT  0x0008
#define PC_XINPUT_START       0x0010
#define PC_XINPUT_LB          0x0100
#define PC_XINPUT_RB          0x0200
#define PC_XINPUT_A           0x1000 /* South */
#define PC_XINPUT_B           0x2000 /* East */
#define PC_XINPUT_X           0x4000 /* West */
#define PC_XINPUT_Y           0x8000 /* North */

static HMODULE s_xinput_dll = NULL;
static xinput_get_state_fn_t s_xinput_get_state = NULL;
static bool s_key_prev[256] = {0};
static hid_stick_nav_t s_kbd_nav = {0};
static hid_stick_nav_t s_gp_nav = {0};
static uint32_t s_gp_prev_btns = 0U;

static void emit_hid(hid_action_t action, hid_source_t src, bool pressed, bool is_repeat, uint32_t now_ms)
{
    if (action == HID_ACTION_NONE) {
        return;
    }
    hid_event_t ev = {
        .action = action,
        .source = src,
        .pressed = pressed,
        .is_repeat = is_repeat,
        .timestamp_ms = now_ms,
    };
    shell_ui_handle_hid_event(&ev);
}

static bool key_down(int vk)
{
    return (vk >= 0 && vk < 256) && ((GetAsyncKeyState(vk) & 0x8000) != 0);
}

static bool key_just_pressed(int vk)
{
    if (vk < 0 || vk >= 256) {
        return false;
    }
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool fired = down && !s_key_prev[vk];
    s_key_prev[vk] = down;
    return fired;
}

static void poll_keyboard(uint32_t now_ms)
{
    bool rep = false;
    hid_action_t dir = hid_stick_nav_step(&s_kbd_nav,
                                          0, 0,
                                          key_down(VK_UP),
                                          key_down(VK_DOWN),
                                          key_down(VK_LEFT),
                                          key_down(VK_RIGHT),
                                          now_ms,
                                          &rep);
    if (dir != HID_ACTION_NONE) {
        emit_hid(dir, HID_SRC_KEYBOARD, true, rep, now_ms);
    }

    if (shell_ui_is_keyboard_open()) {
        char ch = '\0';
        while (pc_display_pop_char(&ch)) {
            shell_ui_handle_text_input(ch);
        }
        /* Sincroniza estado previo sem disparar atalhos enquanto o teclado esta aberto */
        (void)key_just_pressed(VK_RETURN);
        (void)key_just_pressed(VK_SPACE);
        (void)key_just_pressed(VK_ESCAPE);
        (void)key_just_pressed(VK_PRIOR);
        (void)key_just_pressed(VK_NEXT);
        (void)key_just_pressed('H');
        (void)key_just_pressed('R');
        (void)key_just_pressed('T');
        (void)key_just_pressed('P');
        (void)key_just_pressed('G');
        (void)key_just_pressed('W');
        return;
    }

    pc_display_clear_chars();

    if (key_just_pressed(VK_RETURN) || key_just_pressed(VK_SPACE)) {
        emit_hid(HID_ACTION_ENTER, HID_SRC_KEYBOARD, true, false, now_ms);
    }
    if (key_just_pressed(VK_ESCAPE)) {
        emit_hid(HID_ACTION_BACK, HID_SRC_KEYBOARD, true, false, now_ms);
    }
    if (key_just_pressed(VK_PRIOR)) {
        emit_hid(HID_ACTION_PAGE_PREV, HID_SRC_KEYBOARD, true, false, now_ms);
    }
    if (key_just_pressed(VK_NEXT)) {
        emit_hid(HID_ACTION_PAGE_NEXT, HID_SRC_KEYBOARD, true, false, now_ms);
    }
    if (key_just_pressed('H')) {
        emit_hid(HID_ACTION_HOME, HID_SRC_KEYBOARD, true, false, now_ms);
    }
    if (key_just_pressed('R')) {
        (void)pc_mocks_toggle_rotation();
    }
    if (key_just_pressed('T')) {
        pc_mocks_trigger_example();
    }
    if (key_just_pressed('P')) {
        pc_ble_bridge_toggle_local_phone(now_ms);
    }
    if (key_just_pressed('G')) {
        pc_ble_bridge_toggle_local_gps(now_ms);
    }
    if (key_just_pressed('W')) {
        pc_ble_bridge_trigger_wake();
    }
}

static void handle_gamepad_state(int16_t ax,
                                 int16_t ay,
                                 bool up,
                                 bool down,
                                 bool left,
                                 bool right,
                                 uint32_t btns,
                                 uint32_t now_ms)
{
    bool rep = false;
    hid_action_t dir = hid_stick_nav_step(&s_gp_nav, ax, ay, up, down, left, right, now_ms, &rep);
    if (dir != HID_ACTION_NONE) {
        emit_hid(dir, HID_SRC_GAMEPAD, true, rep, now_ms);
    }

    uint32_t rising = btns & (~s_gp_prev_btns);
    s_gp_prev_btns = btns;
    if (rising & (1U << 0)) emit_hid(HID_ACTION_ENTER, HID_SRC_GAMEPAD, true, false, now_ms);     /* South / A */
    if (rising & (1U << 1)) emit_hid(HID_ACTION_ACTION_A, HID_SRC_GAMEPAD, true, false, now_ms);  /* East / B */
    if (rising & (1U << 2)) emit_hid(HID_ACTION_BACK, HID_SRC_GAMEPAD, true, false, now_ms);      /* West / X */
    if (rising & (1U << 3)) emit_hid(HID_ACTION_ACTION_B, HID_SRC_GAMEPAD, true, false, now_ms);  /* North / Y */
    if (rising & (1U << 4)) emit_hid(HID_ACTION_PAGE_PREV, HID_SRC_GAMEPAD, true, false, now_ms); /* LB */
    if (rising & (1U << 5)) emit_hid(HID_ACTION_PAGE_NEXT, HID_SRC_GAMEPAD, true, false, now_ms); /* RB */
    if (rising & (1U << 6)) emit_hid(HID_ACTION_HOME, HID_SRC_GAMEPAD, true, false, now_ms);      /* Start */
}

static bool poll_xinput(uint32_t now_ms)
{
    if (s_xinput_get_state == NULL) {
        return false;
    }
    PC_XINPUT_STATE st;
    memset(&st, 0, sizeof(st));
    if (s_xinput_get_state(0, &st) != ERROR_SUCCESS) {
        return false;
    }

    /* Normalize XInput stick (-32768..32767) -> (-1000..1000); invert Y so up is negative */
    int16_t ax = (int16_t)(((int32_t)st.Gamepad.sThumbLX * 1000) / 32767);
    int16_t ay = (int16_t)(-(((int32_t)st.Gamepad.sThumbLY * 1000) / 32767));
    WORD w = st.Gamepad.wButtons;

    uint32_t btns = 0U;
    if (w & PC_XINPUT_A)     btns |= (1U << 0);
    if (w & PC_XINPUT_B)     btns |= (1U << 1);
    if (w & PC_XINPUT_X)     btns |= (1U << 2);
    if (w & PC_XINPUT_Y)     btns |= (1U << 3);
    if (w & PC_XINPUT_LB)    btns |= (1U << 4);
    if (w & PC_XINPUT_RB)    btns |= (1U << 5);
    if (w & PC_XINPUT_START) btns |= (1U << 6);

    handle_gamepad_state(ax, ay,
                         (w & PC_XINPUT_DPAD_UP) != 0,
                         (w & PC_XINPUT_DPAD_DOWN) != 0,
                         (w & PC_XINPUT_DPAD_LEFT) != 0,
                         (w & PC_XINPUT_DPAD_RIGHT) != 0,
                         btns,
                         now_ms);
    return true;
}

static void poll_winmm(uint32_t now_ms)
{
    JOYINFOEX ji;
    memset(&ji, 0, sizeof(ji));
    ji.dwSize = sizeof(ji);
    ji.dwFlags = JOY_RETURNALL;
    if (joyGetPosEx(JOYSTICKID1, &ji) != JOYERR_NOERROR) {
        return;
    }

    int16_t ax = (int16_t)(((int32_t)ji.dwXpos - 32768) * 1000 / 32768);
    int16_t ay = (int16_t)(((int32_t)ji.dwYpos - 32768) * 1000 / 32768);
    DWORD pov = ji.dwPOV;
    bool up = false, down = false, left = false, right = false;
    if (pov != JOY_POVCENTERED && pov <= 35900U) {
        up = (pov >= 31500U || pov <= 4500U);
        right = (pov >= 4500U && pov <= 13500U);
        down = (pov >= 13500U && pov <= 22500U);
        left = (pov >= 22500U && pov <= 31500U);
    }

    uint32_t btns = 0U;
    if (ji.dwButtons & JOY_BUTTON1) btns |= (1U << 0);
    if (ji.dwButtons & JOY_BUTTON2) btns |= (1U << 1);
    if (ji.dwButtons & JOY_BUTTON3) btns |= (1U << 2);
    if (ji.dwButtons & JOY_BUTTON4) btns |= (1U << 3);
    if (ji.dwButtons & JOY_BUTTON5) btns |= (1U << 4);
    if (ji.dwButtons & JOY_BUTTON6) btns |= (1U << 5);
    if (ji.dwButtons & JOY_BUTTON8) btns |= (1U << 6);

    handle_gamepad_state(ax, ay, up, down, left, right, btns, now_ms);
}

void pc_hid_input_init(void)
{
    hid_stick_nav_reset(&s_kbd_nav);
    hid_stick_nav_reset(&s_gp_nav);
    memset(s_key_prev, 0, sizeof(s_key_prev));
    s_gp_prev_btns = 0U;

    s_xinput_dll = LoadLibraryW(L"xinput1_4.dll");
    if (s_xinput_dll == NULL) {
        s_xinput_dll = LoadLibraryW(L"xinput9_1_0.dll");
    }
    if (s_xinput_dll != NULL) {
        FARPROC proc = GetProcAddress(s_xinput_dll, "XInputGetState");
        if (proc != NULL) {
            memcpy(&s_xinput_get_state, &proc, sizeof(s_xinput_get_state));
        }
    }
}

void pc_hid_input_deinit(void)
{
    s_xinput_get_state = NULL;
    if (s_xinput_dll != NULL) {
        FreeLibrary(s_xinput_dll);
        s_xinput_dll = NULL;
    }
}

void pc_hid_input_poll(HWND hwnd)
{
    if (hwnd == NULL || GetForegroundWindow() != hwnd) {
        return;
    }
    uint32_t now_ms = GetTickCount();
    poll_keyboard(now_ms);
    if (!poll_xinput(now_ms)) {
        poll_winmm(now_ms);
    }
}
