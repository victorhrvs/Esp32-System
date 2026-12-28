#ifndef TWITCH_STORAGE_H
#define TWITCH_STORAGE_H

#include <stdbool.h>
#include <stdint.h>
#include "twitch_irc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TWITCH_MAX_CHANNELS 8

typedef enum {
    TWITCH_FONT_SMALL = 0,  /* 10 px */
    TWITCH_FONT_MEDIUM = 1, /* 12 px (padrao) */
    TWITCH_FONT_LARGE = 2   /* 14 px */
} twitch_font_size_t;

typedef struct {
    uint8_t count;
    char names[TWITCH_MAX_CHANNELS][TWITCH_MAX_CHANNEL_LEN];
} twitch_channel_list_t;

void twitch_storage_reset_defaults(twitch_channel_list_t *list);
bool twitch_storage_load(twitch_channel_list_t *out_list);
bool twitch_storage_save(const twitch_channel_list_t *list);
bool twitch_storage_add_channel(twitch_channel_list_t *list, const char *raw_name);
bool twitch_storage_remove_channel(twitch_channel_list_t *list, const char *name);
twitch_font_size_t twitch_storage_sanitize_font_size(int val);
twitch_font_size_t twitch_storage_load_font_size(void);
bool twitch_storage_save_font_size(twitch_font_size_t sz);
void twitch_storage_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* TWITCH_STORAGE_H */
