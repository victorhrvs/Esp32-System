#ifndef TRACKPAD_STORAGE_H
#define TRACKPAD_STORAGE_H

#include <stdbool.h>
#include <stdint.h>
#include "app_manager.h"
#include "ble_service.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TRACKPAD_SENS_MIN_X10       5U
#define TRACKPAD_SENS_MAX_X10       30U
#define TRACKPAD_SENS_DEFAULT_X10   15U

#define TRACKPAD_SCROLL_SPD_MIN     1U
#define TRACKPAD_SCROLL_SPD_MAX     5U
#define TRACKPAD_SCROLL_SPD_DEFAULT 3U

#define TRACKPAD_MAX_PEERS          4

typedef struct {
    bool pin_bars;
    uint8_t cursor_sens_x10;
    bool natural_scroll;
    bool edge_scroll;
    uint8_t scroll_speed;
    app_orientation_t orientation;
} trackpad_config_t;

void trackpad_storage_defaults(trackpad_config_t *out_cfg);
uint8_t trackpad_storage_clamp_sens(int sens_x10);
uint8_t trackpad_storage_clamp_scroll_speed(int speed);
app_orientation_t trackpad_storage_sanitize_orientation(int orient);

bool trackpad_storage_load_config(trackpad_config_t *out_cfg);
bool trackpad_storage_save_config(const trackpad_config_t *cfg);

bool trackpad_storage_get_ble_addr(uint8_t out_addr[6]);

int trackpad_storage_load_peers(ble_peer_addr_t *out_peers, int max_items);
bool trackpad_storage_add_peer(const uint8_t mac[6], uint8_t addr_type);
bool trackpad_storage_clear_peers(void);

void trackpad_storage_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* TRACKPAD_STORAGE_H */
