#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include "app_manager.h"
#include "clock_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_clock_get_desc(void);

/* Ganchos de inspecao para testes unitarios e simulador */
bool app_clock_is_running(void);
clock_face_style_t app_clock_get_face_style(void);
uint32_t app_clock_get_tick_count(void);
uint32_t app_clock_get_stopwatch_ms(void);
bool app_clock_is_stopwatch_running(void);
uint32_t app_clock_get_timer_remaining_ms(void);
bool app_clock_is_timer_finished(void);

void app_clock_test_toggle_stopwatch(void);
void app_clock_test_lap_stopwatch(void);
void app_clock_test_reset_stopwatch(void);
void app_clock_test_set_timer_sec(uint32_t sec);
void app_clock_test_toggle_timer(void);
void app_clock_test_dismiss_timer(void);
void app_clock_test_toggle_face(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_CLOCK_H */
