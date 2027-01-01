#ifndef SHELL_UI_H
#define SHELL_UI_H

#include <stdbool.h>
#include <stdint.h>
#include "hid_input.h"
#include "app_manager.h"
#include "ui_keyboard.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHELL_SWIPE_CANCEL_DIST 12
#define SHELL_SWIPE_MIN_DX      36

typedef enum {
    SHELL_SWIPE_NONE  = 0,
    SHELL_SWIPE_LEFT  = 1,
    SHELL_SWIPE_RIGHT = 2
} shell_swipe_dir_t;

typedef enum {
    SHELL_GESTURE_LOCK_NONE = 0,
    SHELL_GESTURE_LOCK_HORIZONTAL,
    SHELL_GESTURE_LOCK_VERTICAL,
    SHELL_GESTURE_LOCK_SLIDER
} shell_gesture_lock_t;

typedef struct {
    bool active;
    bool click_canceled;
    int32_t start_x;
    int32_t start_y;
    int32_t last_x;
    int32_t last_y;
    shell_gesture_lock_t lock;
} shell_swipe_tracker_t;

typedef enum {
    SHELL_SUBSCREEN_NONE = 0,
    SHELL_SUBSCREEN_SETTINGS,
    SHELL_SUBSCREEN_WIFI_CONFIG,
    SHELL_SUBSCREEN_BT_CONFIG,
    SHELL_SUBSCREEN_BLE_SCAN,
    SHELL_SUBSCREEN_ROTATION,
    SHELL_SUBSCREEN_THEMES,
    SHELL_SUBSCREEN_ADVANCED,
    SHELL_SUBSCREEN_APP_SETTINGS,
    SHELL_SUBSCREEN_OTA,
    SHELL_SUBSCREEN_GITHUB_OTA,
    SHELL_SUBSCREEN_WIFI_LOGS,
    SHELL_SUBSCREEN_SD_LOGS
} shell_subscreen_t;

typedef struct {
    uint16_t (*get_rotation)(void);
    uint16_t (*on_toggle_rotation)(void);
    bool (*has_rotation_sensor)(void);
    bool (*get_auto_rotation)(void);
    void (*set_auto_rotation)(bool enabled);
    uint8_t (*get_brightness)(void);
    void (*on_set_brightness)(uint8_t brightness, bool persist);
    void (*on_display_settings_changed)(void);
    void (*on_user_activity)(void);
    void (*on_set_orientation)(app_orientation_t orient);
    bool (*get_multitouch)(app_multitouch_state_t *out);
} shell_ui_config_t;

/**
 * @brief Avalia direção do swipe horizontal (lógica pura, testável em host/Unity).
 */
shell_swipe_dir_t shell_evaluate_swipe(int32_t start_x, int32_t start_y,
                                       int32_t end_x, int32_t end_y);

void shell_swipe_tracker_reset(shell_swipe_tracker_t *tr);
void shell_swipe_tracker_begin(shell_swipe_tracker_t *tr,
                               int32_t x, int32_t y, bool on_slider);
bool shell_swipe_tracker_move(shell_swipe_tracker_t *tr, int32_t x, int32_t y);
shell_swipe_dir_t shell_swipe_tracker_end(shell_swipe_tracker_t *tr,
                                          int32_t x, int32_t y);

typedef struct {
    const char *title;
    const char *message;
    const char *confirm_label;
    const char *cancel_label;
    bool destructive;
} ui_confirm_opts_t;

typedef void (*ui_confirm_cb_t)(bool confirmed, void *user_data);

void shell_ui_init(const shell_ui_config_t *cfg);
void shell_ui_refresh_launcher(void);
void shell_ui_refresh_theme(void);
void shell_ui_on_rotation_changed(void);
void shell_ui_deinit(void);

bool shell_ui_open_app(const char *app_id);
void shell_ui_exit_app(void);
void shell_ui_goto_col(int col);
void shell_ui_navigate_swipe(shell_swipe_dir_t dir);
void shell_ui_push_subscreen(shell_subscreen_t sub);
void shell_ui_pop_subscreen(void);
void shell_ui_handle_home_button(void);

int shell_ui_get_current_col(void);
int shell_ui_get_total_cols(void);
int shell_ui_get_subscreen_depth(void);
shell_subscreen_t shell_ui_get_top_subscreen(void);
int32_t shell_ui_get_subscreen_header_height(bool narrow);
int32_t shell_ui_get_subscreen_body_height(void);
bool shell_ui_wants_keep_screen_on(void);

/* Navegacao multi-entrada / HID / Mouse BLE / Passkey */
void shell_ui_handle_hid_event(const hid_event_t *ev);
void shell_ui_handle_mouse_report(int16_t dx, int16_t dy, int8_t wheel, uint8_t buttons);
void shell_ui_set_mouse_visible(bool visible);
bool shell_ui_is_mouse_visible(void);
void shell_ui_get_mouse_pos(int32_t *out_x, int32_t *out_y);
void shell_ui_show_passkey_popup(uint32_t passkey, const uint8_t mac[6]);
void shell_ui_hide_passkey_popup(void);
bool shell_ui_is_passkey_popup_visible(void);
bool shell_ui_is_focus_visible(void);
bool shell_ui_is_focused_clickable(void);
bool shell_ui_is_slider_editing(void);
int shell_ui_get_focus_index(void);
int shell_ui_get_focus_count(void);

/* Teclado virtual de sistema (API unica para sistema e aplicativos) */
bool shell_ui_show_keyboard(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data);
void shell_ui_close_keyboard(void);
bool shell_ui_is_keyboard_open(void);
void shell_ui_handle_text_input(char ch);

/* Popup modal unico de confirmacao (sistema e aplicativos) */
bool shell_ui_show_confirm(const ui_confirm_opts_t *opts, ui_confirm_cb_t cb, void *user_data);
void shell_ui_close_confirm(void);
bool shell_ui_is_confirm_open(void);

/* Visualizador modal paginado de arquivos do microSD (RAM O(1)) */
#define SHELL_SD_MODAL_PAGE_SIZE 20

typedef struct {
    const char *title;
    const char *suffix_filter; /* opcional, ex.: ".csv" */
} ui_sd_files_opts_t;

int shell_ui_calc_sd_page_count(int total_items, int page_size);
int shell_ui_clamp_sd_page(int page, int total_items, int page_size);
bool shell_ui_show_sd_files_modal(const ui_sd_files_opts_t *opts);
void shell_ui_close_sd_files_modal(void);
bool shell_ui_is_sd_files_modal_open(void);
int shell_ui_get_sd_files_modal_page(void);
int shell_ui_get_sd_files_modal_page_count(void);

#ifdef __cplusplus
}
#endif

#endif /* SHELL_UI_H */
