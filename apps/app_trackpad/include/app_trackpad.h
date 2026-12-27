#ifndef APP_TRACKPAD_H
#define APP_TRACKPAD_H

#include <stdbool.h>
#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_trackpad_get_desc(void);
bool app_trackpad_is_running(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_TRACKPAD_H */
