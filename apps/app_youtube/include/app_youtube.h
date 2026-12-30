#ifndef APP_YOUTUBE_H
#define APP_YOUTUBE_H

#include <stdbool.h>
#include <stddef.h>
#include "app_manager.h"
#include "youtube_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

const app_desc_t *app_youtube_get_desc(void);
bool app_youtube_is_running(void);
int app_youtube_get_feed_count(void);
yt_font_size_t app_youtube_get_font_size(void);
bool app_youtube_inject_mock_json_chunk(const char *json_chunk, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* APP_YOUTUBE_H */
