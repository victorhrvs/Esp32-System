#include "wifi_service.h"

#include <string.h>
#include "esp_log.h"

static const char *TAG = "wifi_service";

static int s_refcount = 0;
static bool s_active = false;
static bool s_connected = false;
static wifi_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"

static SemaphoreHandle_t s_wifi_mutex = NULL;
static esp_netif_t *s_sta_netif = NULL;
static bool s_netif_inited = false;
static esp_event_handler_instance_t s_wifi_evt_inst = NULL;
static esp_event_handler_instance_t s_ip_evt_inst = NULL;

static void lock_wifi(void)
{
    if (s_wifi_mutex == NULL) {
        s_wifi_mutex = xSemaphoreCreateMutex();
    }
    if (s_wifi_mutex != NULL) {
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
    }
}

static void unlock_wifi(void)
{
    if (s_wifi_mutex != NULL) {
        xSemaphoreGive(s_wifi_mutex);
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
    }
}

static bool real_init_stack(void)
{
    if (!s_netif_inited) {
        esp_err_t err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
            return false;
        }
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(err));
            return false;
        }
        s_netif_inited = true;
    }

    if (s_sta_netif == NULL) {
        s_sta_netif = esp_netif_create_default_wifi_sta();
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }

    (void)esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                              wifi_event_handler, NULL, &s_wifi_evt_inst);
    (void)esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                              wifi_event_handler, NULL, &s_ip_evt_inst);

    (void)esp_wifi_set_mode(WIFI_MODE_STA);
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start failed: %s", esp_err_to_name(err));
        (void)esp_wifi_deinit();
        return false;
    }

    ESP_LOGI(TAG, "Wi-Fi initialized on demand");
    return true;
}

static void real_deinit_stack(void)
{
    if (s_wifi_evt_inst != NULL) {
        (void)esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_evt_inst);
        s_wifi_evt_inst = NULL;
    }
    if (s_ip_evt_inst != NULL) {
        (void)esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_evt_inst);
        s_ip_evt_inst = NULL;
    }
    (void)esp_wifi_stop();
    (void)esp_wifi_deinit();
    s_connected = false;
    ESP_LOGI(TAG, "Wi-Fi released");
}

static bool real_connect_sta(const char *ssid, const char *password)
{
    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    snprintf((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), "%s", ssid);
    if (password != NULL) {
        snprintf((char *)cfg.sta.password, sizeof(cfg.sta.password), "%s", password);
    }
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) {
        return false;
    }
    return (esp_wifi_connect() == ESP_OK);
}

static void real_disconnect_sta(void)
{
    (void)esp_wifi_disconnect();
    s_connected = false;
}
#else
static void lock_wifi(void) {}
static void unlock_wifi(void) {}
static bool real_init_stack(void) { return true; }
static void real_deinit_stack(void) {}
static bool real_connect_sta(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
    s_connected = true;
    return true;
}
static void real_disconnect_sta(void) { s_connected = false; }
#endif

void wifi_service_set_ops(const wifi_service_ops_t *ops)
{
    lock_wifi();
    if (ops != NULL) {
        s_custom_ops = *ops;
        s_has_custom_ops = true;
    } else {
        memset(&s_custom_ops, 0, sizeof(s_custom_ops));
        s_has_custom_ops = false;
    }
    unlock_wifi();
}

bool wifi_service_acquire(void)
{
    lock_wifi();
    if (s_refcount == 0) {
        bool ok = s_has_custom_ops && s_custom_ops.init_stack != NULL
                      ? s_custom_ops.init_stack()
                      : real_init_stack();
        if (!ok) {
            unlock_wifi();
            return false;
        }
        s_active = true;
    }
    s_refcount++;
    unlock_wifi();
    return true;
}

void wifi_service_release(void)
{
    lock_wifi();
    if (s_refcount <= 0) {
        unlock_wifi();
        return;
    }
    s_refcount--;
    if (s_refcount == 0) {
        if (s_has_custom_ops && s_custom_ops.deinit_stack != NULL) {
            s_custom_ops.deinit_stack();
        } else {
            real_deinit_stack();
        }
        s_active = false;
        s_connected = false;
    }
    unlock_wifi();
}

int wifi_service_get_refcount(void)
{
    return s_refcount;
}

bool wifi_service_is_active(void)
{
    return s_active;
}

bool wifi_service_connect(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    lock_wifi();
    if (!s_active) {
        unlock_wifi();
        return false;
    }
    bool ok = s_has_custom_ops && s_custom_ops.connect_sta != NULL
                  ? s_custom_ops.connect_sta(ssid, password)
                  : real_connect_sta(ssid, password);
    unlock_wifi();
    return ok;
}

void wifi_service_disconnect(void)
{
    lock_wifi();
    if (!s_active) {
        unlock_wifi();
        return;
    }
    if (s_has_custom_ops && s_custom_ops.disconnect_sta != NULL) {
        s_custom_ops.disconnect_sta();
    } else {
        real_disconnect_sta();
    }
    s_connected = false;
    unlock_wifi();
}

bool wifi_service_is_connected(void)
{
    return s_connected;
}
