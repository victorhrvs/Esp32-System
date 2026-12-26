#ifndef PC_SIM_FREERTOS_PORTMACRO_H
#define PC_SIM_FREERTOS_PORTMACRO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0

void pc_critical_enter(void);
void pc_critical_exit(void);

#define portENTER_CRITICAL(mux) do { (void)(mux); pc_critical_enter(); } while (0)
#define portEXIT_CRITICAL(mux)  do { (void)(mux); pc_critical_exit(); } while (0)

#ifdef __cplusplus
}
#endif

#endif /* PC_SIM_FREERTOS_PORTMACRO_H */
