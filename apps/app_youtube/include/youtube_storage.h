#ifndef YOUTUBE_STORAGE_H
#define YOUTUBE_STORAGE_H

#include <stdbool.h>
#include <stdint.h>
#include "youtube_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define YT_MAX_CHANNELS 8

typedef enum {
    YT_FONT_SMALL = 0,  /* 10 px */
    YT_FONT_MEDIUM = 1, /* 12 px (padrao) */
    YT_FONT_LARGE = 2   /* 14 px */
} yt_font_size_t;

typedef struct {
    uint8_t count;
    char names[YT_MAX_CHANNELS][YT_MAX_CHANNEL_LEN];
} yt_channel_list_t;

void youtube_storage_reset_defaults(yt_channel_list_t *list);
bool youtube_storage_load(yt_channel_list_t *out_list);
bool youtube_storage_save(const yt_channel_list_t *list);
bool youtube_storage_add_channel(yt_channel_list_t *list, const char *raw_name);
bool youtube_storage_remove_channel(yt_channel_list_t *list, const char *name);
yt_font_size_t youtube_storage_sanitize_font_size(int val);
yt_font_size_t youtube_storage_load_font_size(void);
bool youtube_storage_save_font_size(yt_font_size_t sz);
void youtube_storage_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* YOUTUBE_STORAGE_H */
