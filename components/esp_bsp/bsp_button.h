#ifndef BSP_BUTTON_H
#define BSP_BUTTON_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bsp_button_init(void);

/**
 * @brief Retorna true uma única vez por clique curto (ativo em nível baixo, com debounce).
 */
bool bsp_button_poll_home_short_press(uint32_t now_ms);

/**
 * @brief Passo puro de debounce (testável sem acionar GPIO físico).
 */
bool bsp_button_debounce_step(bool raw_pressed, uint32_t now_ms);

/**
 * @brief Reinicia o estado interno de debounce para testes unitários.
 */
void bsp_button_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BUTTON_H */
