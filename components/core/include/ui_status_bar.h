#ifndef UI_STATUS_BAR_H
#define UI_STATUS_BAR_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "phone_sync.h"
#include "system_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_STATUS_BAR_HEIGHT_H 26
#define UI_STATUS_BAR_HEIGHT_V 22

typedef enum {
    UI_STATUS_BAR_LAUNCHER_H = 0, /* Esquerda: HH:MM + SEG DD */
    UI_STATUS_BAR_LAUNCHER_V = 1, /* Esquerda: SEG DD (relogio fica no hero) */
    UI_STATUS_BAR_TITLE      = 2, /* Esquerda: titulo customizado */
    UI_STATUS_BAR_CLOCK_ONLY = 3  /* Esquerda: apenas HH:MM */
} ui_status_bar_mode_t;

typedef struct {
    lv_obj_t *bar;
    lv_obj_t *clock_lbl;
    lv_obj_t *left_lbl;
    lv_obj_t *gps_icon;
    lv_obj_t *sd_icon;
    lv_obj_t *bt_icon;
    lv_obj_t *wifi_icon;
    lv_obj_t *bat_grp;
    lv_obj_t *bat_outline;
    lv_obj_t *bat_cap;
    lv_obj_t *bat_fill;
    lv_obj_t *bat_lbl;
    ui_status_bar_mode_t mode;
    bool narrow;
    phone_gps_status_t rendered_gps_state;
} ui_status_bar_t;

int ui_status_bar_voltage_to_pct(float voltage_v);
int32_t ui_status_bar_get_height(bool narrow);

void ui_status_bar_create(ui_status_bar_t *sb,
                          lv_obj_t *parent,
                          ui_status_bar_mode_t mode,
                          const char *title_text);
void ui_status_bar_update(ui_status_bar_t *sb, const system_hal_info_t *info_opt);
phone_gps_status_t ui_status_bar_get_rendered_gps_state(const ui_status_bar_t *sb);

#ifdef __cplusplus
}
#endif

#endif /* UI_STATUS_BAR_H */
