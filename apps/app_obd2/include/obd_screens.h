#ifndef OBD_SCREENS_H
#define OBD_SCREENS_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "obd_reader.h"
#include "efficiency_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*obd_nav_cb_t)(uint8_t page_index);
typedef void (*obd_action_cb_t)(void);

/* Helpers compartilhados de cor */
void obd_color_lerp_rgb(float t,
                        uint8_t r0, uint8_t g0, uint8_t b0,
                        uint8_t r1, uint8_t g1, uint8_t b1,
                        uint8_t *r_out, uint8_t *g_out, uint8_t *b_out);
void obd_color_consumption_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b);
void obd_color_voltage_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b);
void obd_color_coolant_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b);
void obd_color_iat_rgb(float val, uint8_t *r, uint8_t *g, uint8_t *b);
void obd_color_delta_rgb(float delta_kml, uint8_t *r, uint8_t *g, uint8_t *b);
void obd_color_throttle_rgb(float throttle_pct, float ideal_max, uint8_t *r, uint8_t *g, uint8_t *b);

/* Pagina 0: Dashboard 4 barras + Dynamic Island */
void obd_dash_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page, obd_action_cb_t on_priority_changed);
void obd_dash_screen_destroy(void);
void obd_dash_screen_update(const obd_data_t *data, bool active_data, float speed_kmh, bool speed_valid,
                            uint16_t speed_limit_kmh, uint16_t radar_dist_m, bool blink_state);
void obd_dash_screen_update_highlight(obd_priority_t prio);

/* Pagina 1: Eficiencia Civic LX 2005 */
void obd_efficiency_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page);
void obd_efficiency_screen_destroy(void);
void obd_efficiency_screen_update(const eff_snapshot_t *snapshot, float speed_kmh, bool speed_valid);

/* Pagina 2: Velocimetro hero + 4 indicadores circulares */
void obd_speed_screen_create(lv_obj_t *parent, obd_nav_cb_t on_goto_page);
void obd_speed_screen_destroy(void);
void obd_speed_screen_update(const obd_data_t *data, bool active_data, float speed_kmh, bool speed_valid,
                             uint16_t speed_limit_kmh, uint16_t radar_dist_m, bool blink_state);

/* Config. OBD2 (on_open_settings / on_close_settings) */
void obd_settings_screen_create(lv_obj_t *parent, obd_action_cb_t on_state_changed);
void obd_settings_screen_destroy(void);

#ifdef __cplusplus
}
#endif

#endif /* OBD_SCREENS_H */
