#ifndef APP_TWITCH_H
#define APP_TWITCH_H

#include <stdbool.h>
#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_twitch_get_desc(void);
bool app_twitch_is_running(void);
int app_twitch_get_feed_count(void);
bool app_twitch_inject_mock_irc_line(const char *line);

#ifdef __cplusplus
}
#endif

#endif /* APP_TWITCH_H */
