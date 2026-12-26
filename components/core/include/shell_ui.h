#ifndef SHELL_UI_H
#define SHELL_UI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SHELL_SWIPE_NONE  = 0,
    SHELL_SWIPE_LEFT  = 1,
    SHELL_SWIPE_RIGHT = 2
} shell_swipe_dir_t;

typedef enum {
    SHELL_SUBSCREEN_NONE = 0,
    SHELL_SUBSCREEN_SETTINGS,
    SHELL_SUBSCREEN_BLE_SCAN,
    SHELL_SUBSCREEN_APP_SETTINGS
} shell_subscreen_t;

typedef struct {
    uint16_t (*get_rotation)(void);
    uint16_t (*on_toggle_rotation)(void);
    uint8_t (*get_brightness)(void);
    void (*on_set_brightness)(uint8_t brightness);
    void (*on_user_activity)(void);
} shell_ui_config_t;

/**
 * @brief Avalia direção do swipe horizontal (lógica pura, testável em host/Unity).
 */
shell_swipe_dir_t shell_evaluate_swipe(int32_t start_x, int32_t start_y,
                                       int32_t end_x, int32_t end_y);

void shell_ui_init(const shell_ui_config_t *cfg);
void shell_ui_refresh_launcher(void);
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

#ifdef __cplusplus
}
#endif

#endif /* SHELL_UI_H */
