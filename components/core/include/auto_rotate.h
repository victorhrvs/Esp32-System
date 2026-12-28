#ifndef AUTO_ROTATE_H
#define AUTO_ROTATE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AUTO_ROTATE_FLAT_Z_G          (0.80f)
#define AUTO_ROTATE_MIN_AXIS_G        (0.55f)
#define AUTO_ROTATE_HYST_RATIO        (1.45f)
#define AUTO_ROTATE_MIN_MAG_SQ        (0.55f)
#define AUTO_ROTATE_MAX_MAG_SQ        (1.55f)
#define AUTO_ROTATE_DEFAULT_DEBOUNCE_MS (500U)

typedef struct {
    uint16_t current_deg;
    uint16_t candidate_deg;
    bool has_candidate;
    uint32_t candidate_since_ms;
    uint32_t debounce_ms;
} auto_rotate_state_t;

void auto_rotate_init(auto_rotate_state_t *st, uint16_t initial_deg, uint32_t debounce_ms);
void auto_rotate_reset(auto_rotate_state_t *st, uint16_t current_deg);
bool auto_rotate_step(auto_rotate_state_t *st,
                      float ax_g,
                      float ay_g,
                      float az_g,
                      uint32_t now_ms,
                      uint16_t *out_deg);

#ifdef __cplusplus
}
#endif

#endif /* AUTO_ROTATE_H */
