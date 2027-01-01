#include "wifi_service.h"
#include "system_config_loader.h"
#include "system_config_storage.h"
#include "sd_log_service.h"

#include <stdio.h>
#include <stdlib.h>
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
static SemaphoreHandle_t s_connect_mutex = NULL;
static EventGroupHandle_t s_wifi_ev = NULL;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static bool s_netif_inited = false;
static bool s_wifi_started = false;
static esp_event_handler_instance_t s_wifi_evt_inst = NULL;
static esp_event_handler_instance_t s_ip_evt_inst = NULL;

static TaskHandle_t s_sntp_task = NULL;
static volatile bool s_sntp_stop = false;
static volatile bool s_sntp_force = false;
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

static void lock_connect(void)
{
    if (s_connect_mutex == NULL) {
        s_connect_mutex = xSemaphoreCreateMutex();
    }
    if (s_connect_mutex != NULL) {
        xSemaphoreTake(s_connect_mutex, portMAX_DELAY);
    }
}

static void unlock_connect(void)
{
    if (s_connect_mutex != NULL) {
        xSemaphoreGive(s_connect_mutex);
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
    s_wifi_started = true;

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
    if (s_wifi_started) {
        (void)esp_wifi_stop();
        s_wifi_started = false;
    }
    (void)esp_wifi_deinit();
    s_connected = false;
    s_softap_active = false;
    ESP_LOGI(TAG, "Wi-Fi released");
}

static bool real_connect_sta(const char *ssid, const char *password)
{
    ensure_ev_group();
    if (!s_wifi_started) {
        if (esp_wifi_start() != ESP_OK) {
            return false;
        }
        s_wifi_started = true;
    }
    bool was_connected = s_connected;
    (void)esp_wifi_disconnect();
    if (was_connected) {
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    if (s_wifi_ev != NULL) {
        xEventGroupClearBits(s_wifi_ev, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
    }
    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    snprintf((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), "%s", ssid);
    if (password != NULL) {
        snprintf((char *)cfg.sta.password, sizeof(cfg.sta.password), "%s", password);
    }
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) {
        return false;
    }
    if (s_wifi_ev != NULL) {
        xEventGroupClearBits(s_wifi_ev, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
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
    s_wifi_started = false;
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

    s_wifi_started = true;
    s_connected = false;
    ESP_LOGI(TAG, "SoftAP started (SSID=%s, ch=1, max_conn=2)", ssid);
    return true;
}

static void real_stop_softap(bool restart_sta)
{
    (void)esp_wifi_stop();
    s_wifi_started = false;
    (void)esp_wifi_set_mode(WIFI_MODE_STA);
    if (restart_sta) {
        if (esp_wifi_start() == ESP_OK) {
            s_wifi_started = true;
        }
    }
    ESP_LOGI(TAG, "SoftAP stopped");
}

static bool real_get_mac(uint8_t out_mac[6])
{
    return (esp_read_mac(out_mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK);
}

static int cmp_scan_ap_desc(const void *a, const void *b)
{
    const wifi_scan_ap_t *pa = (const wifi_scan_ap_t *)a;
    const wifi_scan_ap_t *pb = (const wifi_scan_ap_t *)b;
    return (int)pb->rssi - (int)pa->rssi;
}

static int real_scan_aps(wifi_scan_ap_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    if (!s_wifi_started) {
        if (esp_wifi_start() != ESP_OK) {
            return 0;
        }
        s_wifi_started = true;
    }
    wifi_scan_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.show_hidden = false;

    esp_err_t err = esp_wifi_scan_start(&cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_scan_start failed: %s", esp_err_to_name(err));
        return 0;
    }

    uint16_t ap_num = 0;
    err = esp_wifi_scan_get_ap_num(&ap_num);
    if (err != ESP_OK || ap_num == 0) {
        return 0;
    }
    if (ap_num > WIFI_SERVICE_MAX_SCAN_RESULTS) {
        ap_num = WIFI_SERVICE_MAX_SCAN_RESULTS;
    }

    wifi_ap_record_t *recs = (wifi_ap_record_t *)calloc(ap_num, sizeof(wifi_ap_record_t));
    if (recs == NULL) {
        return 0;
    }
    err = esp_wifi_scan_get_ap_records(&ap_num, recs);
    if (err != ESP_OK) {
        free(recs);
        return 0;
    }

    int count = 0;
    for (uint16_t i = 0; i < ap_num; i++) {
        const char *ssid = (const char *)recs[i].ssid;
        if (ssid[0] == '\0') {
            continue;
        }
        int existing = -1;
        for (int j = 0; j < count; j++) {
            if (strcmp(out_list[j].ssid, ssid) == 0) {
                existing = j;
                break;
            }
        }
        if (existing >= 0) {
            if (recs[i].rssi > out_list[existing].rssi) {
                out_list[existing].rssi = recs[i].rssi;
                out_list[existing].is_open = (recs[i].authmode == WIFI_AUTH_OPEN);
            }
        } else if (count < max_items) {
            snprintf(out_list[count].ssid, sizeof(out_list[count].ssid), "%s", ssid);
            out_list[count].rssi = recs[i].rssi;
            out_list[count].is_open = (recs[i].authmode == WIFI_AUTH_OPEN);
            count++;
        }
    }
    free(recs);
    if (count > 1) {
        qsort(out_list, (size_t)count, sizeof(wifi_scan_ap_t), cmp_scan_ap_desc);
    }
    return count;
}

static void sntp_fallback_task(void *arg)
{
    (void)arg;
    uint32_t elapsed = 0;
    while (!s_sntp_stop && elapsed < s_sntp_delay_ms) {
        if (!s_sntp_force && wifi_service_is_time_synced()) {
            goto done;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
        elapsed += 250;
    }

    if (s_sntp_stop || (!s_sntp_force && wifi_service_is_time_synced()) || wifi_service_is_softap_active()) {
        goto done;
    }

    ESP_LOGI(TAG, "BLE time not synced; trying SNTP fallback via Wi-Fi");
    if (!wifi_service_acquire()) {
        goto done;
    }

    if (!s_sntp_stop && !wifi_service_is_softap_active() &&
        (wifi_service_is_connected() || wifi_service_connect_known_networks(8000))) {
#if defined(CONFIG_LWIP_SNTP_MAX_SERVERS) && (CONFIG_LWIP_SNTP_MAX_SERVERS >= 2)
        esp_sntp_config_t scfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2,
                                 ESP_SNTP_SERVER_LIST("pool.ntp.org", "time.google.com"));
#else
        esp_sntp_config_t scfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
#endif
        if (esp_netif_sntp_init(&scfg) == ESP_OK) {
            if (!s_sntp_stop && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) == ESP_OK) {
                s_sntp_time_synced = true;
                time_t t_now = time(NULL);
                if (t_now >= (time_t)1767225600) {
                    (void)system_config_save_last_epoch((uint32_t)t_now);
                }
                ESP_LOGI(TAG, "SNTP time synchronized");
                sd_log_service_notify_time_synced();
                notify_time_sync_listeners();
            }
            esp_netif_sntp_deinit();
        }
        if (wifi_service_get_refcount() <= 1) {
            wifi_service_disconnect();
        }
    }

    wifi_service_release();

done:
    s_sntp_force = false;
    s_sntp_task = NULL;
    vTaskDelete(NULL);
}

static void real_start_sntp_fallback(uint32_t delay_ms)
{
    if (s_sntp_task != NULL || wifi_service_is_time_synced()) {
        return;
    }
    s_sntp_stop = false;
    s_sntp_force = false;
    s_sntp_delay_ms = delay_ms;
    if (xTaskCreate(sntp_fallback_task, "sntp_fb", 4096, NULL, 3, &s_sntp_task) != pdPASS) {
        s_sntp_task = NULL;
        ESP_LOGW(TAG, "Failed creating sntp_fb task");
    }
}

static bool real_request_sntp_sync_now(void)
{
    if (s_sntp_task != NULL || wifi_service_is_softap_active()) {
        return false;
    }
    s_sntp_stop = false;
    s_sntp_force = true;
    s_sntp_delay_ms = 0;
    if (xTaskCreate(sntp_fallback_task, "sntp_fb", 4096, NULL, 3, &s_sntp_task) != pdPASS) {
        s_sntp_force = false;
        s_sntp_task = NULL;
        ESP_LOGW(TAG, "Failed creating forced sntp_fb task");
        return false;
    }
    return true;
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
static void lock_connect(void) {}
static void unlock_connect(void) {}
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
static void real_stop_softap(bool restart_sta) { (void)restart_sta; }
static bool real_get_mac(uint8_t out_mac[6])
{
    static const uint8_t s_mock_mac[6] = {0x68, 0xEE, 0x8F, 0xDA, 0xE1, 0x40};
    memcpy(out_mac, s_mock_mac, 6);
    return true;
}
static int real_scan_aps(wifi_scan_ap_t *out_list, int max_items)
{
    static const wifi_scan_ap_t s_mock_aps[2] = {
        { .ssid = "Casa_5G", .rssi = -48, .is_open = false },
        { .ssid = "Cafe_Livre", .rssi = -67, .is_open = true },
    };
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    int n = (max_items < 2) ? max_items : 2;
    for (int i = 0; i < n; i++) {
        out_list[i] = s_mock_aps[i];
    }
    return n;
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
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    s_sntp_force = false;
#endif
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
    lock_connect();
    if (!s_active || s_softap_active) {
        unlock_connect();
        return false;
    }
    if (s_connected) {
        unlock_connect();
        return true;
    }
    uint32_t wait_ms = (timeout_per_net_ms > 0U) ? timeout_per_net_ms : 8000U;
    bool connected = false;

    /* 1. Prioriza redes salvas na NVS pela tela Configurar Wi-Fi */
    system_wifi_network_t nvs_nets[SYSTEM_CONFIG_MAX_WIFI_NETWORKS];
    int nvs_count = system_config_load_wifi_networks(nvs_nets, SYSTEM_CONFIG_MAX_WIFI_NETWORKS);
    for (int i = 0; i < nvs_count; i++) {
        if (nvs_nets[i].ssid[0] == '\0') {
            continue;
        }
        if (wifi_service_is_softap_active()) {
            unlock_connect();
            return false;
        }
        if (wifi_service_connect(nvs_nets[i].ssid, nvs_nets[i].password)) {
            if (s_has_custom_ops && s_custom_ops.connect_sta != NULL) {
                s_connected = true;
                connected = true;
                break;
            }
            if (real_wait_sta_connected(wait_ms)) {
                ESP_LOGI(TAG, "Connected to NVS Wi-Fi network #%d", i);
                connected = true;
                break;
            }
        }
    }

    /* 2. Fallback para redes fixas em system_config.h (sem duplicar SSIDs ja tentados) */
    for (int i = 0; !connected && i < SYS_WIFI_NETWORK_COUNT; i++) {
        if (is_placeholder_ssid(SYS_WIFI_NETWORKS[i].ssid)) {
            continue;
        }
        bool dup = false;
        for (int j = 0; j < nvs_count; j++) {
            if (strcmp(nvs_nets[j].ssid, SYS_WIFI_NETWORKS[i].ssid) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        if (wifi_service_is_softap_active()) {
            unlock_connect();
            return false;
        }
        if (wifi_service_connect(SYS_WIFI_NETWORKS[i].ssid, SYS_WIFI_NETWORKS[i].password)) {
            if (s_has_custom_ops && s_custom_ops.connect_sta != NULL) {
                s_connected = true;
                connected = true;
                break;
            }
            if (real_wait_sta_connected(wait_ms)) {
                ESP_LOGI(TAG, "Connected to fallback Wi-Fi network #%d", i);
                connected = true;
                break;
            }
        }
    }
    unlock_connect();
    return connected;
}

int wifi_service_scan(wifi_scan_ap_t *out_list, int max_items)
{
    if (out_list == NULL || max_items <= 0) {
        return 0;
    }
    lock_wifi();
    if (!s_active || s_softap_active) {
        unlock_wifi();
        return 0;
    }
    int count = (s_has_custom_ops && s_custom_ops.scan_aps != NULL)
                    ? s_custom_ops.scan_aps(out_list, max_items)
                    : real_scan_aps(out_list, max_items);
    unlock_wifi();
    return count;
}

bool wifi_service_test_connect(const char *ssid, const char *password, uint32_t timeout_ms)
{
    if (ssid == NULL || ssid[0] == '\0' || !s_active || s_softap_active) {
        return false;
    }
    uint32_t wait_ms = (timeout_ms > 0U) ? timeout_ms : 8000U;
    bool ok = false;
    if (wifi_service_connect(ssid, password)) {
        if (s_has_custom_ops && s_custom_ops.connect_sta != NULL) {
            ok = true;
        } else {
            ok = real_wait_sta_connected(wait_ms);
        }
    }
    wifi_service_disconnect();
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
        real_stop_softap(s_refcount > 1);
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
    return (s_ble_time_synced || s_sntp_time_synced);
}

void wifi_service_start_sntp_fallback(uint32_t delay_ms)
{
    real_start_sntp_fallback(delay_ms);
}

void wifi_service_stop_sntp_fallback(void)
{
    real_stop_sntp_fallback();
}

bool wifi_service_request_sntp_sync_now(void)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (!s_has_custom_ops) {
        return real_request_sntp_sync_now();
    }
#endif
    if (wifi_service_is_softap_active()) {
        return false;
    }
    s_sntp_time_synced = true;
    notify_time_sync_listeners();
    return true;
}
