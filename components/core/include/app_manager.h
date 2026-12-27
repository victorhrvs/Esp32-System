#ifndef APP_MANAGER_H
#define APP_MANAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "hid_input.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_MAX_COUNT    12
#define APP_MAX_TRIGGERS 8
#define APP_MAX_PAGES    6

typedef enum {
    APP_ORIENTATION_SYSTEM       = 0,
    APP_ORIENTATION_PORTRAIT_0   = 1,
    APP_ORIENTATION_PORTRAIT_180 = 2,
    APP_ORIENTATION_LANDSCAPE    = 3
} app_orientation_t;

typedef struct {
    uint8_t count;
    int16_t x[2];
    int16_t y[2];
    int8_t sim_wheel;
    bool sim_rbutton;
} app_multitouch_state_t;

typedef struct {
    void (*request_exit_to_launcher)(void);
    void (*notify_activity)(void);
    void (*goto_page)(uint8_t page_index);
    void (*open_app_settings)(void);
    void (*set_display_orientation)(app_orientation_t orient);
    bool (*get_multitouch)(app_multitouch_state_t *out);
} app_runtime_api_t;

typedef struct {
    const char *id;
    const char *name;
    const char *subtitle;
    const char *icon_symbol;
    uint32_t accent_color_hex;
    uint8_t page_count;
    bool capture_touch_gestures;

    bool (*on_start)(const app_runtime_api_t *api);
    void (*on_stop)(void);

    void (*on_create_page)(uint8_t page_index, lv_obj_t *parent);
    void (*on_destroy_page)(uint8_t page_index);

    void (*on_open_settings)(lv_obj_t *parent);
    void (*on_close_settings)(void);
    void (*on_orientation_changed)(int32_t disp_w, int32_t disp_h);

    bool (*wants_keep_screen_on)(void);
    void (*on_periodic_tick)(uint32_t dt_ms);
    bool (*on_hid_event)(const hid_event_t *ev);
} app_desc_t;

typedef struct {
    const char *name;
    const char *app_id;
    void *ctx;
    bool (*should_activate)(void *ctx);
    bool auto_switch;
} app_trigger_t;

typedef struct {
    void (*on_app_started)(const app_desc_t *app);
    void (*on_app_stopped)(const app_desc_t *app);
    void (*on_activity)(void);
    void (*on_goto_page)(uint8_t page_index);
    void (*on_open_app_settings)(void);
    void (*on_set_orientation)(app_orientation_t orient);
    bool (*on_get_multitouch)(app_multitouch_state_t *out);
} app_manager_hooks_t;

void app_manager_init(const app_manager_hooks_t *hooks);
void app_manager_reset(void);

bool app_manager_register(const app_desc_t *app);
int app_manager_get_count(void);
const app_desc_t *app_manager_get_at(int index);
const app_desc_t *app_manager_find_by_id(const char *app_id);

bool app_manager_launch(const char *app_id);
bool app_manager_stop_active(void);
const app_desc_t *app_manager_get_active(void);
bool app_manager_wants_keep_screen_on(void);
void app_manager_tick(uint32_t dt_ms);
bool app_manager_dispatch_hid(const hid_event_t *ev);

bool app_manager_register_trigger(const app_trigger_t *trigger);
void app_manager_poll_triggers(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MANAGER_H */
