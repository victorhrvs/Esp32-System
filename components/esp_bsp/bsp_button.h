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

#ifdef __cplusplus
}
#endif

#endif /* BSP_BUTTON_H */
