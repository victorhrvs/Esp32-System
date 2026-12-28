#ifndef TWITCH_STORAGE_H
#define TWITCH_STORAGE_H

#include <stdbool.h>
#include <stdint.h>
#include "twitch_irc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TWITCH_MAX_CHANNELS 8

typedef struct {
    uint8_t count;
    char names[TWITCH_MAX_CHANNELS][TWITCH_MAX_CHANNEL_LEN];
} twitch_channel_list_t;

void twitch_storage_reset_defaults(twitch_channel_list_t *list);
bool twitch_storage_load(twitch_channel_list_t *out_list);
bool twitch_storage_save(const twitch_channel_list_t *list);
bool twitch_storage_add_channel(twitch_channel_list_t *list, const char *raw_name);
bool twitch_storage_remove_channel(twitch_channel_list_t *list, const char *name);
void twitch_storage_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* TWITCH_STORAGE_H */
