#ifndef PC_SIM_FREERTOS_H
#define PC_SIM_FREERTOS_H

#include <stdint.h>
#include "freertos/portmacro.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);

#define pdPASS   1
#define pdFAIL   0
#define pdTRUE   1
#define pdFALSE  0
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))

BaseType_t xTaskCreate(TaskFunction_t task_fn,
                       const char *name,
                       uint32_t stack_depth,
                       void *parameters,
                       UBaseType_t priority,
                       TaskHandle_t *created_task);
void vTaskDelete(TaskHandle_t task_to_delete);
void vTaskDelay(TickType_t ticks_to_delay);

#ifdef __cplusplus
}
#endif

#endif /* PC_SIM_FREERTOS_H */
