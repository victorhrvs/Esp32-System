#ifndef APP_EXAMPLE_H
#define APP_EXAMPLE_H

#include <stdint.h>
#include <stdbool.h>
#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_example_get_desc(void);

/* Helpers de inspeção para testes unitários e smoke test do simulador */
uint32_t app_example_get_counter(void);
uint32_t app_example_get_step(void);
bool app_example_is_running(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_EXAMPLE_H */
