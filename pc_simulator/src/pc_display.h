#ifndef PC_DISPLAY_H
#define PC_DISPLAY_H

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PC_DISPLAY_HOR_RES  320
#define PC_DISPLAY_VER_RES  172
#define PC_DISPLAY_MIN_ZOOM 1
#define PC_DISPLAY_MAX_ZOOM 6

lv_display_t *pc_display_init(const wchar_t *title, int initial_zoom);
void pc_display_deinit(void);

HWND pc_display_get_hwnd(void);
bool pc_display_pump_events(void);

int pc_display_get_zoom(void);
bool pc_display_set_zoom(int zoom);
bool pc_display_set_logical_size(int hor_res, int ver_res);
bool pc_display_get_logical_size(int *out_w, int *out_h);
bool pc_display_set_rotation_deg(uint16_t deg);
bool pc_display_save_bmp(const char *filepath);
bool pc_display_get_multitouch(app_multitouch_state_t *out);
bool pc_display_get_client_size(int *out_w, int *out_h);
int pc_display_snap_zoom(int client_w, int client_h, WPARAM sizing_edge);
bool pc_display_pop_char(char *out_ch);
void pc_display_clear_chars(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_DISPLAY_H */
