#ifndef WIFI_CONFIG_SCREEN_H
#define WIFI_CONFIG_SCREEN_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void wifi_config_screen_init(lv_obj_t *parent);
void wifi_config_screen_deinit(void);

/* Helpers para testes automatizados / diagnostico */
int wifi_config_screen_get_scan_count(void);
void wifi_config_screen_trigger_scan(void);
void wifi_config_screen_trigger_manual_add(void);
void wifi_config_screen_trigger_test_network(const char *ssid, const char *password);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_CONFIG_SCREEN_H */
