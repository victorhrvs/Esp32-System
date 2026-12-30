#ifndef CLOCK_STORAGE_H
#define CLOCK_STORAGE_H

#include <stdbool.h>
#include <time.h>
#include "clock_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

bool clock_storage_load_prefs(clock_prefs_t *out_prefs);
bool clock_storage_save_prefs(const clock_prefs_t *prefs);
void clock_storage_reset_for_test(void);

bool clock_time_get_local(struct tm *out_tm, bool *out_valid);
bool clock_time_adjust_hm(int delta_hours, int delta_minutes);

#ifdef __cplusplus
}
#endif

#endif /* CLOCK_STORAGE_H */
