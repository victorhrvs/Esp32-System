#include "wifi_service.h"
#include "system_config_loader.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"

static const char *TAG = "wifi_service";

#define MAX_TIME_SYNC_CBS 4

static int s_refcount = 0;
static bool s_active = false;
static bool s_connected = false;
static bool s_softap_active = false;
static bool s_ble_time_synced = false;
static bool s_sntp_time_synced = false;
static wifi_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;
static wifi_time_sync_cb_t s_time_cbs[MAX_TIME_SYNC_CBS] = {0};

static void notify_time_sync_listeners(void)
{
    for (int i = 0; i < MAX_TIME_SYNC_CBS; i++) {
        if (s_time_cbs[i] != NULL) {
            s_time_cbs[i]();
        }
    }
}

static bool is_placeholder_ssid(const char *ssid)
{
    return (ssid == NULL || ssid[0] == '\0' || strcmp(ssid, "YOUR_WIFI_SSID") == 0);
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_mac.h"

#define WIFI_GOT_IP_BIT (1U << 0)
#define WIFI_FAIL_BIT   (1U << 1)

static SemaphoreHandle_t s_wifi_mutex = NULL;
static EventGroupHandle_t s_wifi_ev = NULL;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static bool s_netif_inited = false;
static esp_event_handler_instance_t s_wifi_evt_inst = NULL;
static esp_event_handler_instance_t s_ip_evt_inst = NULL;

static TaskHandle_t s_sntp_task = NULL;
static volatile bool s_sntp_stop = false;
static volatile uint32_t s_sntp_delay_ms = 15000U;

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

static void ensure_ev_group(void)
{
    if (s_wifi_ev == NULL) {
        s_wifi_ev = xEventGroupCreate();
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        if (s_wifi_ev != NULL) {
            xEventGroupSetBits(s_wifi_ev, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
        if (s_wifi_ev != NULL) {
            xEventGroupSetBits(s_wifi_ev, WIFI_GOT_IP_BIT);
        }
    }
}

static bool real_init_stack(void)
{
    ensure_ev_group();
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
    s_softap_active = false;
    ESP_LOGI(TAG, "Wi-Fi released");
}

static bool real_connect_sta(const char *ssid, const char *password)
{
    ensure_ev_group();
    if (s_wifi_ev != NULL) {
        xEventGroupClearBits(s_wifi_ev, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
    }
    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    snprintf((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), "%s", ssid);
    if (password != NULL) {
        snprintf((char *)cfg.sta.password, sizeof(cfg.sta.password), "%s", password);
    }
    (void)esp_wifi_disconnect();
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

static bool real_wait_sta_connected(uint32_t timeout_ms)
{
    ensure_ev_group();
    if (s_wifi_ev == NULL) {
        return s_connected;
    }
    EventBits_t bits = xEventGroupWaitBits(s_wifi_ev,
                                           WIFI_GOT_IP_BIT | WIFI_FAIL_BIT,
                                           pdFALSE, pdFALSE,
                                           pdMS_TO_TICKS(timeout_ms));
    return (bits & WIFI_GOT_IP_BIT) != 0;
}

static bool real_start_softap(const char *ssid, const char *password)
{
    if (s_ap_netif == NULL) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
        if (s_ap_netif == NULL) {
            ESP_LOGE(TAG, "Failed to create default Wi-Fi AP netif");
            return false;
        }
    }

    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    snprintf((char *)cfg.ap.ssid, sizeof(cfg.ap.ssid), "%s", ssid);
    cfg.ap.ssid_len = (uint8_t)strlen(ssid);
    snprintf((char *)cfg.ap.password, sizeof(cfg.ap.password), "%s", password);
    cfg.ap.channel = 1;
    cfg.ap.max_connection = 2;
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.ap.pmf_cfg.capable = true;
    cfg.ap.pmf_cfg.required = false;

    (void)esp_wifi_stop();
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_mode(AP) failed: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_wifi_set_config(WIFI_IF_AP, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_config(AP) failed: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start(AP) failed: %s", esp_err_to_name(err));
        return false;
    }

    s_connected = false;
    ESP_LOGI(TAG, "SoftAP started (SSID=%s, ch=1, max_conn=2)", ssid);
    return true;
}

static void real_stop_softap(void)
{
    (void)esp_wifi_stop();
    (void)esp_wifi_set_mode(WIFI_MODE_STA);
    (void)esp_wifi_start();
    ESP_LOGI(TAG, "SoftAP stopped");
}

static bool real_get_mac(uint8_t out_mac[6])
{
    return (esp_read_mac(out_mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK);
}

static void sntp_fallback_task(void *arg)
{
    (void)arg;
    uint32_t elapsed = 0;
    while (!s_sntp_stop && elapsed < s_sntp_delay_ms) {
        if (wifi_service_is_time_synced()) {
            goto done;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
        elapsed += 250;
    }

    if (s_sntp_stop || wifi_service_is_time_synced() || wifi_service_is_softap_active()) {
        goto done;
    }

    ESP_LOGI(TAG, "BLE time not synced; trying SNTP fallback via Wi-Fi");
    if (!wifi_service_acquire()) {
        goto done;
    }

    if (!s_sntp_stop && !wifi_service_is_softap_active() &&
        wifi_service_connect_known_networks(8000)) {
        esp_sntp_config_t scfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (esp_netif_sntp_init(&scfg) == ESP_OK) {
            if (!s_sntp_stop && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) == ESP_OK) {
                s_sntp_time_synced = true;
                ESP_LOGI(TAG, "SNTP time synchronized");
                notify_time_sync_listeners();
            }
            esp_netif_sntp_deinit();
        }
        wifi_service_disconnect();
    }

    wifi_service_release();

done:
    s_sntp_task = NULL;
    vTaskDelete(NULL);
}

static void real_start_sntp_fallback(uint32_t delay_ms)
{
    if (s_sntp_task != NULL || wifi_service_is_time_synced()) {
        return;
    }
    s_sntp_stop = false;
    s_sntp_delay_ms = delay_ms;
    if (xTaskCreate(sntp_fallback_task, "sntp_fb", 4096, NULL, 3, &s_sntp_task) != pdPASS) {
        s_sntp_task = NULL;
        ESP_LOGW(TAG, "Failed creating sntp_fb task");
    }
}

static void real_stop_sntp_fallback(void)
{
    s_sntp_stop = true;
    int wait_ms = 0;
    while (s_sntp_task != NULL && wait_ms < 2000) {
        vTaskDelay(pdMS_TO_TICKS(25));
        wait_ms += 25;
    }
}
#else
static void lock_wifi(void) {}
static void unlock_wifi(void) {}
static bool real_init_stack(void) { return true; }
static void real_deinit_stack(void) { s_softap_active = false; }
static bool real_connect_sta(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
    s_connected = true;
    return true;
}
static void real_disconnect_sta(void) { s_connected = false; }
static bool real_wait_sta_connected(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return s_connected;
}
static bool real_start_softap(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
    s_connected = false;
    return true;
}
static void real_stop_softap(void) {}
static bool real_get_mac(uint8_t out_mac[6])
{
    static const uint8_t s_mock_mac[6] = {0x68, 0xEE, 0x8F, 0xDA, 0xE1, 0x40};
    memcpy(out_mac, s_mock_mac, 6);
    return true;
}
static void real_start_sntp_fallback(uint32_t delay_ms) { (void)delay_ms; }
static void real_stop_sntp_fallback(void) {}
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

void wifi_service_reset_for_test(void)
{
    wifi_service_stop_sntp_fallback();
    lock_wifi();
    s_refcount = 0;
    s_active = false;
    s_connected = false;
    s_softap_active = false;
    s_ble_time_synced = false;
    s_sntp_time_synced = false;
    memset(&s_custom_ops, 0, sizeof(s_custom_ops));
    s_has_custom_ops = false;
    memset(s_time_cbs, 0, sizeof(s_time_cbs));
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
        s_softap_active = false;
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
    if (!s_active || s_softap_active) {
        unlock_wifi();
        return false;
    }
    bool ok = s_has_custom_ops && s_custom_ops.connect_sta != NULL
                  ? s_custom_ops.connect_sta(ssid, password)
                  : real_connect_sta(ssid, password);
    unlock_wifi();
    return ok;
}

bool wifi_service_connect_known_networks(uint32_t timeout_per_net_ms)
{
    if (!s_active || s_softap_active) {
        return false;
    }
    uint32_t wait_ms = (timeout_per_net_ms > 0U) ? timeout_per_net_ms : 8000U;
    for (int i = 0; i < SYS_WIFI_NETWORK_COUNT; i++) {
        if (is_placeholder_ssid(SYS_WIFI_NETWORKS[i].ssid)) {
            continue;
        }
        if (wifi_service_is_softap_active()) {
            return false;
        }
        if (wifi_service_connect(SYS_WIFI_NETWORKS[i].ssid, SYS_WIFI_NETWORKS[i].password)) {
            if (s_has_custom_ops && s_custom_ops.connect_sta != NULL) {
                s_connected = true;
                return true;
            }
            if (real_wait_sta_connected(wait_ms)) {
                ESP_LOGI(TAG, "Connected to known Wi-Fi network #%d", i);
                return true;
            }
        }
    }
    return false;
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

bool wifi_service_start_softap(const char *ssid, const char *password)
{
    if (ssid == NULL || password == NULL) {
        return false;
    }
    size_t ssid_len = strlen(ssid);
    size_t pass_len = strlen(password);
    if (ssid_len == 0 || ssid_len > 32 || pass_len < 8 || pass_len > 63) {
        return false;
    }

    lock_wifi();
    if (!s_active) {
        unlock_wifi();
        return false;
    }
    bool ok = s_has_custom_ops && s_custom_ops.start_softap != NULL
                  ? s_custom_ops.start_softap(ssid, password)
                  : real_start_softap(ssid, password);
    if (ok) {
        s_softap_active = true;
        s_connected = false;
    }
    unlock_wifi();
    return ok;
}

void wifi_service_stop_softap(void)
{
    lock_wifi();
    if (!s_active || !s_softap_active) {
        unlock_wifi();
        return;
    }
    if (s_has_custom_ops && s_custom_ops.stop_softap != NULL) {
        s_custom_ops.stop_softap();
    } else {
        real_stop_softap();
    }
    s_softap_active = false;
    unlock_wifi();
}

bool wifi_service_is_softap_active(void)
{
    return s_softap_active;
}

bool wifi_service_get_mac(uint8_t out_mac[6])
{
    if (out_mac == NULL) {
        return false;
    }
    lock_wifi();
    bool ok = s_has_custom_ops && s_custom_ops.get_mac != NULL
                  ? s_custom_ops.get_mac(out_mac)
                  : real_get_mac(out_mac);
    unlock_wifi();
    return ok;
}

void wifi_service_register_time_sync_cb(wifi_time_sync_cb_t cb)
{
    if (cb == NULL) {
        return;
    }
    for (int i = 0; i < MAX_TIME_SYNC_CBS; i++) {
        if (s_time_cbs[i] == cb) {
            return;
        }
    }
    for (int i = 0; i < MAX_TIME_SYNC_CBS; i++) {
        if (s_time_cbs[i] == NULL) {
            s_time_cbs[i] = cb;
            return;
        }
    }
}

void wifi_service_unregister_time_sync_cb(wifi_time_sync_cb_t cb)
{
    if (cb == NULL) {
        return;
    }
    for (int i = 0; i < MAX_TIME_SYNC_CBS; i++) {
        if (s_time_cbs[i] == cb) {
            s_time_cbs[i] = NULL;
            return;
        }
    }
}

void wifi_service_notify_ble_time_synced(void)
{
    s_ble_time_synced = true;
    notify_time_sync_listeners();
}

bool wifi_service_is_ble_time_synced(void)
{
    return s_ble_time_synced;
}

bool wifi_service_is_time_synced(void)
{
    if (s_ble_time_synced || s_sntp_time_synced) {
        return true;
    }
    time_t now = time(NULL);
    return (now >= 1700000000);
}

void wifi_service_start_sntp_fallback(uint32_t delay_ms)
{
    real_start_sntp_fallback(delay_ms);
}

void wifi_service_stop_sntp_fallback(void)
{
    real_stop_sntp_fallback();
}
