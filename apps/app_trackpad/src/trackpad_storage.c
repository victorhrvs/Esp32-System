#include "trackpad_storage.h"

#include <string.h>

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_random.h"
#include "esp_log.h"

static const char *TAG = "trackpad_storage";
#define TRK_NVS_NAMESPACE "trk_cfg"
#define TRK_KEY_PIN       "pin_bars"
#define TRK_KEY_SENS      "sens_x10"
#define TRK_KEY_NAT_SCR   "nat_scr"
#define TRK_KEY_EDGE_SCR  "edge_scr"
#define TRK_KEY_SCR_SPD   "scr_spd"
#define TRK_KEY_ORIENT    "orient"
#define TRK_KEY_ADDR      "ble_addr"
#define TRK_KEY_PEERS     "peers"
#else
static bool s_mem_inited = false;
static trackpad_config_t s_mem_cfg;
static bool s_mem_has_addr = false;
static uint8_t s_mem_addr[6];
static ble_peer_addr_t s_mem_peers[TRACKPAD_MAX_PEERS];
static int s_mem_peer_count = 0;

static void ensure_mem_init(void)
{
    if (!s_mem_inited) {
        trackpad_storage_defaults(&s_mem_cfg);
        s_mem_has_addr = false;
        memset(s_mem_addr, 0, sizeof(s_mem_addr));
        memset(s_mem_peers, 0, sizeof(s_mem_peers));
        s_mem_peer_count = 0;
        s_mem_inited = true;
    }
}

void trackpad_storage_reset_for_test(void)
{
    s_mem_inited = false;
    ensure_mem_init();
}
#endif

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
void trackpad_storage_reset_for_test(void)
{
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_all(h);
        (void)nvs_commit(h);
        nvs_close(h);
    }
}
#endif

void trackpad_storage_defaults(trackpad_config_t *out_cfg)
{
    if (out_cfg == NULL) {
        return;
    }
    out_cfg->pin_bars = false;
    out_cfg->cursor_sens_x10 = TRACKPAD_SENS_DEFAULT_X10;
    out_cfg->natural_scroll = true;
    out_cfg->edge_scroll = true;
    out_cfg->scroll_speed = TRACKPAD_SCROLL_SPD_DEFAULT;
    out_cfg->orientation = APP_ORIENTATION_SYSTEM;
}

uint8_t trackpad_storage_clamp_sens(int sens_x10)
{
    if (sens_x10 < (int)TRACKPAD_SENS_MIN_X10) {
        return TRACKPAD_SENS_MIN_X10;
    }
    if (sens_x10 > (int)TRACKPAD_SENS_MAX_X10) {
        return TRACKPAD_SENS_MAX_X10;
    }
    return (uint8_t)sens_x10;
}

uint8_t trackpad_storage_clamp_scroll_speed(int speed)
{
    if (speed < (int)TRACKPAD_SCROLL_SPD_MIN) {
        return TRACKPAD_SCROLL_SPD_MIN;
    }
    if (speed > (int)TRACKPAD_SCROLL_SPD_MAX) {
        return TRACKPAD_SCROLL_SPD_MAX;
    }
    return (uint8_t)speed;
}

app_orientation_t trackpad_storage_sanitize_orientation(int orient)
{
    if (orient == (int)APP_ORIENTATION_PORTRAIT_0) {
        return APP_ORIENTATION_PORTRAIT_0;
    }
    if (orient == (int)APP_ORIENTATION_PORTRAIT_180) {
        return APP_ORIENTATION_PORTRAIT_180;
    }
    if (orient == (int)APP_ORIENTATION_LANDSCAPE) {
        return APP_ORIENTATION_LANDSCAPE;
    }
    return APP_ORIENTATION_SYSTEM;
}

bool trackpad_storage_load_config(trackpad_config_t *out_cfg)
{
    if (out_cfg == NULL) {
        return false;
    }
    trackpad_storage_defaults(out_cfg);

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint8_t v = 0;
    if (nvs_get_u8(h, TRK_KEY_PIN, &v) == ESP_OK) {
        out_cfg->pin_bars = (v != 0U);
    }
    if (nvs_get_u8(h, TRK_KEY_SENS, &v) == ESP_OK) {
        out_cfg->cursor_sens_x10 = trackpad_storage_clamp_sens((int)v);
    }
    if (nvs_get_u8(h, TRK_KEY_NAT_SCR, &v) == ESP_OK) {
        out_cfg->natural_scroll = (v != 0U);
    }
    if (nvs_get_u8(h, TRK_KEY_EDGE_SCR, &v) == ESP_OK) {
        out_cfg->edge_scroll = (v != 0U);
    }
    if (nvs_get_u8(h, TRK_KEY_SCR_SPD, &v) == ESP_OK) {
        out_cfg->scroll_speed = trackpad_storage_clamp_scroll_speed((int)v);
    }
    if (nvs_get_u8(h, TRK_KEY_ORIENT, &v) == ESP_OK) {
        out_cfg->orientation = trackpad_storage_sanitize_orientation((int)v);
    }
    nvs_close(h);
    return true;
#else
    ensure_mem_init();
    *out_cfg = s_mem_cfg;
    return true;
#endif
}

bool trackpad_storage_save_config(const trackpad_config_t *cfg)
{
    if (cfg == NULL) {
        return false;
    }
    trackpad_config_t clean = {
        .pin_bars = cfg->pin_bars,
        .cursor_sens_x10 = trackpad_storage_clamp_sens((int)cfg->cursor_sens_x10),
        .natural_scroll = cfg->natural_scroll,
        .edge_scroll = cfg->edge_scroll,
        .scroll_speed = trackpad_storage_clamp_scroll_speed((int)cfg->scroll_speed),
        .orientation = trackpad_storage_sanitize_orientation((int)cfg->orientation),
    };

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s'", TRK_NVS_NAMESPACE);
        return false;
    }
    esp_err_t err = ESP_OK;
    err |= nvs_set_u8(h, TRK_KEY_PIN, clean.pin_bars ? 1U : 0U);
    err |= nvs_set_u8(h, TRK_KEY_SENS, clean.cursor_sens_x10);
    err |= nvs_set_u8(h, TRK_KEY_NAT_SCR, clean.natural_scroll ? 1U : 0U);
    err |= nvs_set_u8(h, TRK_KEY_EDGE_SCR, clean.edge_scroll ? 1U : 0U);
    err |= nvs_set_u8(h, TRK_KEY_SCR_SPD, clean.scroll_speed);
    err |= nvs_set_u8(h, TRK_KEY_ORIENT, (uint8_t)clean.orientation);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
#else
    ensure_mem_init();
    s_mem_cfg = clean;
    return true;
#endif
}

bool trackpad_storage_get_ble_addr(uint8_t out_addr[6])
{
    if (out_addr == NULL) {
        return false;
    }

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        size_t len = 6;
        esp_err_t err = nvs_get_blob(h, TRK_KEY_ADDR, out_addr, &len);
        nvs_close(h);
        if (err == ESP_OK && len == 6) {
            ble_service_format_static_random_addr(out_addr);
            return true;
        }
    }

    esp_fill_random(out_addr, 6);
    ble_service_format_static_random_addr(out_addr);

    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_set_blob(h, TRK_KEY_ADDR, out_addr, 6);
        (void)nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "Generated dedicated Trackpad BLE random static addr");
    return true;
#else
    ensure_mem_init();
    if (!s_mem_has_addr) {
        uint8_t def[6] = {0x3A, 0x54, 0x52, 0x4B, 0x01, 0xC7};
        ble_service_format_static_random_addr(def);
        memcpy(s_mem_addr, def, 6);
        s_mem_has_addr = true;
    }
    memcpy(out_addr, s_mem_addr, 6);
    return true;
#endif
}

int trackpad_storage_load_peers(ble_peer_addr_t *out_peers, int max_items)
{
    if (out_peers == NULL || max_items <= 0) {
        return 0;
    }

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return 0;
    }
    ble_peer_addr_t stored[TRACKPAD_MAX_PEERS];
    size_t len = sizeof(stored);
    esp_err_t err = nvs_get_blob(h, TRK_KEY_PEERS, stored, &len);
    nvs_close(h);
    if (err != ESP_OK || len == 0) {
        return 0;
    }
    int count = (int)(len / sizeof(ble_peer_addr_t));
    if (count > TRACKPAD_MAX_PEERS) {
        count = TRACKPAD_MAX_PEERS;
    }
    if (count > max_items) {
        count = max_items;
    }
    memcpy(out_peers, stored, (size_t)count * sizeof(ble_peer_addr_t));
    return count;
#else
    ensure_mem_init();
    int n = (s_mem_peer_count < max_items) ? s_mem_peer_count : max_items;
    if (n > 0) {
        memcpy(out_peers, s_mem_peers, (size_t)n * sizeof(ble_peer_addr_t));
    }
    return n;
#endif
}

bool trackpad_storage_add_peer(const uint8_t mac[6], uint8_t addr_type)
{
    if (mac == NULL) {
        return false;
    }
    bool all_zero = true;
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0U) {
            all_zero = false;
            break;
        }
    }
    if (all_zero) {
        return false;
    }

    ble_peer_addr_t peers[TRACKPAD_MAX_PEERS];
    int count = trackpad_storage_load_peers(peers, TRACKPAD_MAX_PEERS);
    for (int i = 0; i < count; i++) {
        if (memcmp(peers[i].mac, mac, 6) == 0 && peers[i].addr_type == addr_type) {
            return true; /* Ja salvo */
        }
    }
    if (count >= TRACKPAD_MAX_PEERS) {
        return false;
    }
    memcpy(peers[count].mac, mac, 6);
    peers[count].addr_type = addr_type;
    count++;

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_set_blob(h, TRK_KEY_PEERS, peers, (size_t)count * sizeof(ble_peer_addr_t));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
#else
    ensure_mem_init();
    memcpy(s_mem_peers, peers, (size_t)count * sizeof(ble_peer_addr_t));
    s_mem_peer_count = count;
    return true;
#endif
}

bool trackpad_storage_clear_peers(void)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    nvs_handle_t h;
    if (nvs_open(TRK_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_erase_key(h, TRK_KEY_PEERS);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
#else
    ensure_mem_init();
    memset(s_mem_peers, 0, sizeof(s_mem_peers));
    s_mem_peer_count = 0;
    return true;
#endif
}
