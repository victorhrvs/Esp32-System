#include "pc_display.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windowsx.h>

#define PC_DISPLAY_PIXEL_COUNT (PC_DISPLAY_HOR_RES * PC_DISPLAY_VER_RES)

typedef struct {
    BITMAPINFOHEADER bmiHeader;
    DWORD bmiColorMask[3];
} bitmapinfo_rgb565_t;

static const wchar_t *k_window_class = L"ESP32S3.PcSim.Window";

static bool s_class_registered = false;
static HWND s_hwnd = NULL;
static lv_display_t *s_disp = NULL;
static lv_indev_t *s_pointer_indev = NULL;

static int s_zoom = 3;
static int s_cur_hor_res = PC_DISPLAY_HOR_RES;
static int s_cur_ver_res = PC_DISPLAY_VER_RES;
static bool s_should_close = false;
static bool s_adjusting_size = false;

static lv_point_t s_ptr_point = {0, 0};
static bool s_ptr_pressed = false;
static bool s_ptr_rbutton = false;
static int32_t s_wheel_acc = 0;

#define PC_CHAR_QUEUE_LEN 32
static char s_char_q[PC_CHAR_QUEUE_LEN];
static int s_char_head = 0;
static int s_char_tail = 0;

static void push_char(char ch)
{
    int next = (s_char_head + 1) % PC_CHAR_QUEUE_LEN;
    if (next != s_char_tail) {
        s_char_q[s_char_head] = ch;
        s_char_head = next;
    }
}

static uint16_t s_lv_buf[PC_DISPLAY_PIXEL_COUNT];
static uint16_t s_present_buf[PC_DISPLAY_PIXEL_COUNT];
static bitmapinfo_rgb565_t s_bmi;

static int clamp_int(int val, int min_val, int max_val)
{
    if (val < min_val) {
        return min_val;
    }
    if (val > max_val) {
        return max_val;
    }
    return val;
}

static uint32_t pc_tick_cb(void)
{
    LARGE_INTEGER freq;
    LARGE_INTEGER count;
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0 &&
        QueryPerformanceCounter(&count)) {
        return (uint32_t)((count.QuadPart * 1000LL) / freq.QuadPart);
    }
    return (uint32_t)GetTickCount64();
}

static void pc_delay_cb(uint32_t ms)
{
    Sleep(ms);
}

static void get_frame_overhead(HWND hwnd, int *out_dw, int *out_dh)
{
    RECT win_rect;
    RECT cli_rect;
    if (hwnd != NULL &&
        GetWindowRect(hwnd, &win_rect) &&
        GetClientRect(hwnd, &cli_rect)) {
        *out_dw = (win_rect.right - win_rect.left) - (cli_rect.right - cli_rect.left);
        *out_dh = (win_rect.bottom - win_rect.top) - (cli_rect.bottom - cli_rect.top);
        return;
    }
    *out_dw = 0;
    *out_dh = 0;
}

static void apply_client_size(HWND hwnd, int zoom, bool move_window, int x, int y)
{
    if (hwnd == NULL) {
        return;
    }
    int target_cw = s_cur_hor_res * zoom;
    int target_ch = s_cur_ver_res * zoom;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | (move_window ? 0U : SWP_NOMOVE);

    s_adjusting_size = true;
    for (int pass = 0; pass < 2; pass++) {
        int dw = 0;
        int dh = 0;
        get_frame_overhead(hwnd, &dw, &dh);
        SetWindowPos(hwnd, NULL, x, y, target_cw + dw, target_ch + dh, flags);
        flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE;

        RECT cli;
        if (GetClientRect(hwnd, &cli) &&
            (cli.right - cli.left) == target_cw &&
            (cli.bottom - cli.top) == target_ch) {
            break;
        }
    }
    s_adjusting_size = false;
}

static void blit_to_hdc(HWND hwnd, HDC hdc)
{
    if (hwnd == NULL || hdc == NULL) {
        return;
    }
    RECT client_rect;
    if (!GetClientRect(hwnd, &client_rect)) {
        return;
    }
    int dst_w = client_rect.right - client_rect.left;
    int dst_h = client_rect.bottom - client_rect.top;
    if (dst_w <= 0 || dst_h <= 0) {
        return;
    }

    SetStretchBltMode(hdc, COLORONCOLOR);
    StretchDIBits(
        hdc,
        0,
        0,
        dst_w,
        dst_h,
        0,
        0,
        s_cur_hor_res,
        s_cur_ver_res,
        s_present_buf,
        (const BITMAPINFO *)&s_bmi,
        DIB_RGB_COLORS,
        SRCCOPY);
}

static void pc_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)area;
    if (px_map != NULL) {
        if (lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_180) {
            const uint16_t *src = (const uint16_t *)px_map;
            for (int i = 0; i < PC_DISPLAY_PIXEL_COUNT; i++) {
                s_present_buf[i] = src[PC_DISPLAY_PIXEL_COUNT - 1 - i];
            }
        } else {
            memcpy(s_present_buf, px_map, sizeof(s_present_buf));
        }
    }

    if (lv_display_flush_is_last(disp) && s_hwnd != NULL && IsWindow(s_hwnd)) {
        HDC hdc = GetDC(s_hwnd);
        if (hdc != NULL) {
            blit_to_hdc(s_hwnd, hdc);
            ReleaseDC(s_hwnd, hdc);
        }
    }

    lv_display_flush_ready(disp);
}

static void update_pointer_pos(LPARAM lParam)
{
    int zoom = (s_zoom > 0) ? s_zoom : 1;
    int lx = GET_X_LPARAM(lParam) / zoom;
    int ly = GET_Y_LPARAM(lParam) / zoom;
    s_ptr_point.x = clamp_int(lx, 0, s_cur_hor_res - 1);
    s_ptr_point.y = clamp_int(ly, 0, s_cur_ver_res - 1);
}

static void pc_pointer_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = s_ptr_point;
    data->state = s_ptr_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

int pc_display_snap_zoom(int client_w, int client_h, WPARAM sizing_edge)
{
    if (client_w < 0) {
        client_w = 0;
    }
    if (client_h < 0) {
        client_h = 0;
    }

    int k = 1;
    if (sizing_edge == WMSZ_LEFT || sizing_edge == WMSZ_RIGHT) {
        k = (client_w + (s_cur_hor_res / 2)) / s_cur_hor_res;
    } else if (sizing_edge == WMSZ_TOP || sizing_edge == WMSZ_BOTTOM) {
        k = (client_h + (s_cur_ver_res / 2)) / s_cur_ver_res;
    } else {
        int rx = (client_w * 1000) / s_cur_hor_res;
        int ry = (client_h * 1000) / s_cur_ver_res;
        k = (rx + ry + 1000) / 2000;
    }

    return clamp_int(k, PC_DISPLAY_MIN_ZOOM, PC_DISPLAY_MAX_ZOOM);
}

static LRESULT CALLBACK pc_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_GETMINMAXINFO: {
            if (s_hwnd != NULL) {
                MINMAXINFO *mmi = (MINMAXINFO *)lParam;
                int dw = 0;
                int dh = 0;
                get_frame_overhead(hwnd, &dw, &dh);
                mmi->ptMinTrackSize.x = (s_cur_hor_res * PC_DISPLAY_MIN_ZOOM) + dw;
                mmi->ptMinTrackSize.y = (s_cur_ver_res * PC_DISPLAY_MIN_ZOOM) + dh;
                mmi->ptMaxTrackSize.x = (s_cur_hor_res * PC_DISPLAY_MAX_ZOOM) + dw;
                mmi->ptMaxTrackSize.y = (s_cur_ver_res * PC_DISPLAY_MAX_ZOOM) + dh;
                return 0;
            }
            break;
        }
        case WM_SIZING: {
            RECT *rect = (RECT *)lParam;
            int dw = 0;
            int dh = 0;
            get_frame_overhead(hwnd, &dw, &dh);

            int cw = (rect->right - rect->left) - dw;
            int ch = (rect->bottom - rect->top) - dh;
            int k = pc_display_snap_zoom(cw, ch, wParam);
            int tw = (s_cur_hor_res * k) + dw;
            int th = (s_cur_ver_res * k) + dh;

            if (wParam == WMSZ_LEFT || wParam == WMSZ_TOPLEFT || wParam == WMSZ_BOTTOMLEFT) {
                rect->left = rect->right - tw;
            } else {
                rect->right = rect->left + tw;
            }

            if (wParam == WMSZ_TOP || wParam == WMSZ_TOPLEFT || wParam == WMSZ_TOPRIGHT) {
                rect->top = rect->bottom - th;
            } else {
                rect->bottom = rect->top + th;
            }

            s_zoom = k;
            return TRUE;
        }
        case WM_SIZE: {
            if (!s_adjusting_size && wParam != SIZE_MINIMIZED) {
                int cw = LOWORD(lParam);
                int ch = HIWORD(lParam);
                if (cw > 0 && ch > 0) {
                    int k = pc_display_snap_zoom(cw, ch, 0);
                    s_zoom = k;
                    if (cw != s_cur_hor_res * k || ch != s_cur_ver_res * k) {
                        apply_client_size(hwnd, k, false, 0, 0);
                    }
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT *suggested = (const RECT *)lParam;
            if (suggested != NULL) {
                apply_client_size(hwnd, s_zoom, true, suggested->left, suggested->top);
            } else {
                apply_client_size(hwnd, s_zoom, false, 0, 0);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (hdc != NULL) {
                blit_to_hdc(hwnd, hdc);
                EndPaint(hwnd, &ps);
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetCapture(hwnd);
            update_pointer_pos(lParam);
            s_ptr_pressed = true;
            return 0;
        case WM_MOUSEMOVE:
            update_pointer_pos(lParam);
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            update_pointer_pos(lParam);
            s_ptr_pressed = false;
            return 0;
        case WM_RBUTTONDOWN:
            update_pointer_pos(lParam);
            s_ptr_rbutton = true;
            return 0;
        case WM_RBUTTONUP:
            update_pointer_pos(lParam);
            s_ptr_rbutton = false;
            return 0;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            s_wheel_acc += delta / WHEEL_DELTA;
            return 0;
        }
        case WM_CHAR: {
            WPARAM ch = wParam;
            if ((ch >= 0x20U && ch <= 0x7EU) || ch == 0x08U || ch == 0x0DU || ch == 0x1BU) {
                push_char((char)ch);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            s_ptr_pressed = false;
            s_ptr_rbutton = false;
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            s_should_close = true;
            s_hwnd = NULL;
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

lv_display_t *pc_display_init(const wchar_t *title, int initial_zoom)
{
    if (s_hwnd != NULL || s_disp != NULL) {
        pc_display_deinit();
    }

    s_zoom = clamp_int(initial_zoom, PC_DISPLAY_MIN_ZOOM, PC_DISPLAY_MAX_ZOOM);
    s_cur_hor_res = PC_DISPLAY_HOR_RES;
    s_cur_ver_res = PC_DISPLAY_VER_RES;
    s_should_close = false;
    s_adjusting_size = false;
    s_ptr_point.x = 0;
    s_ptr_point.y = 0;
    s_ptr_pressed = false;
    s_ptr_rbutton = false;
    s_wheel_acc = 0;

    memset(s_lv_buf, 0, sizeof(s_lv_buf));
    memset(s_present_buf, 0, sizeof(s_present_buf));
    memset(&s_bmi, 0, sizeof(s_bmi));
    s_bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    s_bmi.bmiHeader.biWidth = PC_DISPLAY_HOR_RES;
    s_bmi.bmiHeader.biHeight = -PC_DISPLAY_VER_RES;
    s_bmi.bmiHeader.biPlanes = 1;
    s_bmi.bmiHeader.biBitCount = 16;
    s_bmi.bmiHeader.biCompression = BI_BITFIELDS;
    s_bmi.bmiColorMask[0] = 0xF800;
    s_bmi.bmiColorMask[1] = 0x07E0;
    s_bmi.bmiColorMask[2] = 0x001F;

    if (!s_class_registered) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = pc_wnd_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.hbrBackground = NULL;
        wc.lpszClassName = k_window_class;
        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return NULL;
        }
        s_class_registered = true;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME;
    s_hwnd = CreateWindowExW(
        0,
        k_window_class,
        (title != NULL) ? title : L"ESP32-S3 PC Simulator",
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        PC_DISPLAY_HOR_RES * s_zoom,
        PC_DISPLAY_VER_RES * s_zoom,
        NULL,
        NULL,
        GetModuleHandleW(NULL),
        NULL);
    if (s_hwnd == NULL) {
        return NULL;
    }

    apply_client_size(s_hwnd, s_zoom, false, 0, 0);
    ShowWindow(s_hwnd, SW_SHOW);
    UpdateWindow(s_hwnd);

    lv_tick_set_cb(pc_tick_cb);
    lv_delay_set_cb(pc_delay_cb);

    s_disp = lv_display_create(PC_DISPLAY_HOR_RES, PC_DISPLAY_VER_RES);
    if (s_disp == NULL) {
        DestroyWindow(s_hwnd);
        (void)pc_display_pump_events();
        return NULL;
    }

    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_disp, s_lv_buf, NULL, sizeof(s_lv_buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(s_disp, pc_flush_cb);

    s_pointer_indev = lv_indev_create();
    if (s_pointer_indev != NULL) {
        lv_indev_set_type(s_pointer_indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(s_pointer_indev, pc_pointer_read_cb);
        lv_indev_set_display(s_pointer_indev, s_disp);
    }

    return s_disp;
}

void pc_display_deinit(void)
{
    if (s_pointer_indev != NULL) {
        lv_indev_delete(s_pointer_indev);
        s_pointer_indev = NULL;
    }
    if (s_disp != NULL) {
        lv_display_delete(s_disp);
        s_disp = NULL;
    }
    if (s_hwnd != NULL && IsWindow(s_hwnd)) {
        DestroyWindow(s_hwnd);
    }

    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    s_hwnd = NULL;
    s_should_close = true;
}

HWND pc_display_get_hwnd(void)
{
    return s_hwnd;
}

bool pc_display_pump_events(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            s_should_close = true;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (!s_should_close && s_hwnd != NULL && IsWindow(s_hwnd));
}

int pc_display_get_zoom(void)
{
    return s_zoom;
}

bool pc_display_set_zoom(int zoom)
{
    if (s_hwnd == NULL || !IsWindow(s_hwnd)) {
        return false;
    }
    s_zoom = clamp_int(zoom, PC_DISPLAY_MIN_ZOOM, PC_DISPLAY_MAX_ZOOM);
    apply_client_size(s_hwnd, s_zoom, false, 0, 0);
    InvalidateRect(s_hwnd, NULL, FALSE);
    return true;
}

bool pc_display_set_logical_size(int hor_res, int ver_res)
{
    if (hor_res <= 0 || ver_res <= 0) {
        return false;
    }
    if ((hor_res * ver_res) > PC_DISPLAY_PIXEL_COUNT) {
        return false;
    }
    if (s_cur_hor_res == hor_res && s_cur_ver_res == ver_res) {
        return true;
    }
    s_cur_hor_res = hor_res;
    s_cur_ver_res = ver_res;
    s_bmi.bmiHeader.biWidth = hor_res;
    s_bmi.bmiHeader.biHeight = -ver_res;
    memset(s_lv_buf, 0, sizeof(s_lv_buf));
    memset(s_present_buf, 0, sizeof(s_present_buf));

    s_ptr_point.x = clamp_int(s_ptr_point.x, 0, s_cur_hor_res - 1);
    s_ptr_point.y = clamp_int(s_ptr_point.y, 0, s_cur_ver_res - 1);

    if (s_disp != NULL) {
        lv_display_set_resolution(s_disp, hor_res, ver_res);
    }
    if (s_hwnd != NULL && IsWindow(s_hwnd)) {
        apply_client_size(s_hwnd, s_zoom, false, 0, 0);
        InvalidateRect(s_hwnd, NULL, FALSE);
    }
    return true;
}

bool pc_display_get_logical_size(int *out_w, int *out_h)
{
    if (out_w != NULL) {
        *out_w = s_cur_hor_res;
    }
    if (out_h != NULL) {
        *out_h = s_cur_ver_res;
    }
    return true;
}

bool pc_display_set_rotation_deg(uint16_t deg)
{
    if (deg != 0U && deg != 90U && deg != 180U && deg != 270U) {
        return false;
    }
    int hor = (deg == 0U || deg == 180U) ? PC_DISPLAY_VER_RES : PC_DISPLAY_HOR_RES;
    int ver = (deg == 0U || deg == 180U) ? PC_DISPLAY_HOR_RES : PC_DISPLAY_VER_RES;
    lv_display_rotation_t lv_rot = (deg == 180U || deg == 270U)
                                       ? LV_DISPLAY_ROTATION_180
                                       : LV_DISPLAY_ROTATION_0;

    if (s_disp != NULL) {
        lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_0);
    }
    if (!pc_display_set_logical_size(hor, ver)) {
        return false;
    }
    if (s_disp != NULL) {
        lv_display_set_rotation(s_disp, lv_rot);
        lv_obj_t *scr = lv_screen_active();
        if (scr != NULL) {
            lv_obj_invalidate(scr);
        }
    }
    if (s_hwnd != NULL && IsWindow(s_hwnd)) {
        wchar_t title[64];
        swprintf(title, 64, L"ESP32-S3 Modular System (%dx%d - %u deg)", hor, ver, (unsigned)deg);
        SetWindowTextW(s_hwnd, title);
    }
    return true;
}

bool pc_display_save_bmp(const char *filepath)
{
    if (filepath == NULL || s_cur_hor_res <= 0 || s_cur_ver_res <= 0) {
        return false;
    }
    FILE *fp = fopen(filepath, "wb");
    if (fp == NULL) {
        return false;
    }

    int w = s_cur_hor_res;
    int h = s_cur_ver_res;
    int row_bytes = w * 3;
    int pad_bytes = (4 - (row_bytes % 4)) % 4;
    int stride = row_bytes + pad_bytes;
    uint32_t img_size = (uint32_t)(stride * h);
    uint32_t file_size = 54U + img_size;

    uint8_t header[54];
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    header[2] = (uint8_t)(file_size & 0xFFU);
    header[3] = (uint8_t)((file_size >> 8) & 0xFFU);
    header[4] = (uint8_t)((file_size >> 16) & 0xFFU);
    header[5] = (uint8_t)((file_size >> 24) & 0xFFU);
    header[10] = 54;
    header[14] = 40;
    header[18] = (uint8_t)(w & 0xFF);
    header[19] = (uint8_t)((w >> 8) & 0xFF);
    header[20] = (uint8_t)((w >> 16) & 0xFF);
    header[21] = (uint8_t)((w >> 24) & 0xFF);
    header[22] = (uint8_t)(h & 0xFF);
    header[23] = (uint8_t)((h >> 8) & 0xFF);
    header[24] = (uint8_t)((h >> 16) & 0xFF);
    header[25] = (uint8_t)((h >> 24) & 0xFF);
    header[26] = 1;
    header[28] = 24;
    header[34] = (uint8_t)(img_size & 0xFFU);
    header[35] = (uint8_t)((img_size >> 8) & 0xFFU);
    header[36] = (uint8_t)((img_size >> 16) & 0xFFU);
    header[37] = (uint8_t)((img_size >> 24) & 0xFFU);

    if (fwrite(header, 1, sizeof(header), fp) != sizeof(header)) {
        fclose(fp);
        return false;
    }

    uint8_t row[PC_DISPLAY_HOR_RES * 3 + 4];
    for (int y = h - 1; y >= 0; y--) {
        memset(row, 0, (size_t)stride);
        const uint16_t *src = &s_present_buf[y * w];
        for (int x = 0; x < w; x++) {
            uint16_t px = src[x];
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1FU);
            uint8_t g6 = (uint8_t)((px >> 5) & 0x3FU);
            uint8_t b5 = (uint8_t)(px & 0x1FU);
            row[x * 3 + 0] = (uint8_t)((b5 << 3) | (b5 >> 2));
            row[x * 3 + 1] = (uint8_t)((g6 << 2) | (g6 >> 4));
            row[x * 3 + 2] = (uint8_t)((r5 << 3) | (r5 >> 2));
        }
        if (fwrite(row, 1, (size_t)stride, fp) != (size_t)stride) {
            fclose(fp);
            return false;
        }
    }

    fclose(fp);
    return true;
}

bool pc_display_get_multitouch(app_multitouch_state_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (s_ptr_pressed) {
        out->count = 1U;
        out->x[0] = (int16_t)s_ptr_point.x;
        out->y[0] = (int16_t)s_ptr_point.y;
    }
    out->sim_rbutton = s_ptr_rbutton;
    if (s_wheel_acc != 0) {
        int32_t w = s_wheel_acc;
        if (w > 127) w = 127;
        if (w < -127) w = -127;
        out->sim_wheel = (int8_t)w;
        s_wheel_acc = 0;
    }
    return true;
}

bool pc_display_get_client_size(int *out_w, int *out_h)
{
    if (s_hwnd == NULL || !IsWindow(s_hwnd)) {
        return false;
    }
    RECT cli;
    if (!GetClientRect(s_hwnd, &cli)) {
        return false;
    }
    if (out_w != NULL) {
        *out_w = cli.right - cli.left;
    }
    if (out_h != NULL) {
        *out_h = cli.bottom - cli.top;
    }
    return true;
}

bool pc_display_pop_char(char *out_ch)
{
    if (out_ch == NULL || s_char_tail == s_char_head) {
        return false;
    }
    *out_ch = s_char_q[s_char_tail];
    s_char_tail = (s_char_tail + 1) % PC_CHAR_QUEUE_LEN;
    return true;
}

void pc_display_clear_chars(void)
{
    s_char_tail = s_char_head;
}
