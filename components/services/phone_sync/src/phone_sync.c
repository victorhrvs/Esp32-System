#include "phone_sync.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "sd_log_service.h"
#include "system_config_storage.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static SemaphoreHandle_t s_ps_mutex = NULL;
static void lock_ps(void)
{
    if (s_ps_mutex == NULL) {
        s_ps_mutex = xSemaphoreCreateMutex();
    }
    if (s_ps_mutex != NULL) {
        xSemaphoreTake(s_ps_mutex, portMAX_DELAY);
    }
}
static void unlock_ps(void)
{
    if (s_ps_mutex != NULL) {
        xSemaphoreGive(s_ps_mutex);
    }
}
static uint32_t ps_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}
#else
#ifdef PC_SIMULATOR
#include "lvgl.h"
static uint32_t ps_now_ms(void) { return lv_tick_get(); }
#else
static uint32_t ps_now_ms(void) { return 0U; }
#endif
static void lock_ps(void) {}
static void unlock_ps(void) {}
#endif

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static const char *TAG = "phone_sync";
#endif

#define PHONE_JITTER_DIST_M    1.5
#define PHONE_JITTER_SPEED_KMH 2.5

static int s_refcount = 0;
static bool s_boot_hold = false;
static bool s_active = false;
static bool s_phone_connected = false;
static phone_sync_telemetry_provider_t s_telemetry_provider = NULL;
static phone_sync_observer_t s_observer = {0};
static bool s_has_observer = false;

static bool s_has_prev_pos = false;
static double s_prev_lat = 0.0;
static double s_prev_lon = 0.0;
static uint32_t s_prev_ms = 0U;
static uint32_t s_last_packet_ms = 0U;
static bool s_has_speed_sample = false;
static float s_last_speed_kmh = 0.0f;
static uint16_t s_speed_limit_kmh = 0U;
static uint16_t s_radar_dist_m = 0U;
static bool s_first_gps_rx_logged = false;
static bool s_r19_expired_logged = false;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static uint32_t s_last_r19_warn_ms = 0U;
#endif
static char s_lat_str[32] = "";
static char s_lon_str[32] = "";

static double haversine_meters(double lat1_deg, double lon1_deg, double lat2_deg, double lon2_deg)
{
    const double r_earth = 6371000.0;
    const double deg2rad = 0.017453292519943295;
    double dlat = (lat2_deg - lat1_deg) * deg2rad;
    double dlon = (lon2_deg - lon1_deg) * deg2rad;
    double lat1 = lat1_deg * deg2rad;
    double lat2 = lat2_deg * deg2rad;

    double s_dlat = sin(dlat * 0.5);
    double s_dlon = sin(dlon * 0.5);
    double a = s_dlat * s_dlat + cos(lat1) * cos(lat2) * s_dlon * s_dlon;
    double c = 2.0 * atan2(sqrt(a), sqrt(fmax(0.0, 1.0 - a)));
    return r_earth * c;
}

static bool parse_double_token(const char *tok, double *out)
{
    if (tok == NULL || tok[0] == '\0' || out == NULL) {
        return false;
    }
    char *endp = NULL;
    double v = strtod(tok, &endp);
    if (endp == tok) {
        return false;
    }
    while (*endp == ' ' || *endp == '\r' || *endp == '\n' || *endp == '\t') {
        endp++;
    }
    if (*endp != '\0' || !isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

static void reset_gps_state_locked(void)
{
    s_has_prev_pos = false;
    s_prev_lat = 0.0;
    s_prev_lon = 0.0;
    s_prev_ms = 0U;
    s_last_packet_ms = 0U;
    s_has_speed_sample = false;
    s_last_speed_kmh = 0.0f;
    s_speed_limit_kmh = 0U;
    s_radar_dist_m = 0U;
    s_first_gps_rx_logged = false;
    s_r19_expired_logged = false;
    s_lat_str[0] = '\0';
    s_lon_str[0] = '\0';
}

static void ble_cb_phone_connected(const uint8_t mac[6])
{
    (void)mac;
    phone_sync_on_connection_changed(true);
}

static void ble_cb_phone_disconnected(void)
{
    phone_sync_on_connection_changed(false);
}

static void ble_cb_phone_time_sync(uint32_t epoch_sec)
{
    phone_sync_on_time_sync(epoch_sec);
}

static void ble_cb_phone_gps_rx(const char *payload)
{
    phone_sync_on_gps_payload(payload, ps_now_ms());
}

static int ble_cb_phone_obd_read(char *buf, size_t max_len)
{
    if (s_telemetry_provider != NULL) {
        return s_telemetry_provider(buf, max_len);
    }
    return 0;
}

static void register_ble_hooks(void)
{
    ble_phone_callbacks_t cbs = {
        .on_phone_connected = ble_cb_phone_connected,
        .on_phone_disconnected = ble_cb_phone_disconnected,
        .on_phone_time_sync = ble_cb_phone_time_sync,
        .on_phone_gps_rx = ble_cb_phone_gps_rx,
        .on_phone_obd_read = ble_cb_phone_obd_read,
    };
    ble_service_register_phone_callbacks(&cbs);
}

static bool bring_up_ble_unlocked(void)
{
    register_ble_hooks();
    if (!ble_service_acquire()) {
        return false;
    }
    if (!ble_service_set_phone_server_enabled(true)) {
        ble_service_release();
        return false;
    }
    return true;
}

static void tear_down_ble_unlocked(void)
{
    (void)ble_service_set_phone_server_enabled(false);
    ble_service_register_phone_callbacks(NULL);
    ble_service_release();
}

bool phone_sync_acquire(void)
{
    lock_ps();
    bool need_activate = !s_active;
    s_refcount++;
    if (need_activate) {
        s_active = true;
    }
    unlock_ps();

    if (need_activate && !bring_up_ble_unlocked()) {
        lock_ps();
        s_refcount--;
        s_active = false;
        unlock_ps();
        return false;
    }
    return true;
}

void phone_sync_release(void)
{
    bool need_deactivate = false;
    lock_ps();
    if (s_refcount <= 0) {
        unlock_ps();
        return;
    }
    s_refcount--;
    if (s_active && s_refcount == 0 && !s_boot_hold) {
        s_active = false;
        s_phone_connected = false;
        reset_gps_state_locked();
        need_deactivate = true;
    }
    unlock_ps();

    if (need_deactivate) {
        tear_down_ble_unlocked();
    }
}

int phone_sync_get_refcount(void)
{
    return s_refcount;
}

bool phone_sync_is_active(void)
{
    return s_active;
}

bool phone_sync_boot_init(void)
{
    bool enabled = system_config_load_phone_sync_boot(false);
    if (!enabled) {
        return false;
    }
    lock_ps();
    s_boot_hold = true;
    bool need_activate = !s_active;
    if (need_activate) {
        s_active = true;
    }
    unlock_ps();

    if (need_activate && !bring_up_ble_unlocked()) {
        lock_ps();
        s_boot_hold = false;
        s_active = false;
        unlock_ps();
        return false;
    }
    return true;
}

bool phone_sync_set_boot_enabled(bool enabled)
{
    bool saved = system_config_save_phone_sync_boot(enabled);
    bool need_activate = false;
    bool need_deactivate = false;

    lock_ps();
    s_boot_hold = enabled;
    if (enabled && !s_active) {
        s_active = true;
        need_activate = true;
    } else if (!enabled && s_active && s_refcount == 0) {
        s_active = false;
        s_phone_connected = false;
        reset_gps_state_locked();
        need_deactivate = true;
    }
    unlock_ps();

    if (need_activate && !bring_up_ble_unlocked()) {
        lock_ps();
        s_boot_hold = false;
        s_active = false;
        unlock_ps();
    } else if (need_deactivate) {
        tear_down_ble_unlocked();
    }
    return saved;
}

bool phone_sync_get_boot_enabled(void)
{
    return system_config_load_phone_sync_boot(false);
}

bool phone_sync_is_connected(void)
{
    return s_phone_connected;
}

void phone_sync_on_connection_changed(bool connected)
{
    void (*cb)(bool) = NULL;
    lock_ps();
    s_phone_connected = connected;
    if (!connected) {
        reset_gps_state_locked();
    }
    if (s_has_observer) {
        cb = s_observer.on_connection_changed;
    }
    unlock_ps();
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    ESP_LOGI(TAG, "Android phone %s (0xFF50)", connected ? "connected" : "disconnected");
#endif

    if (cb != NULL) {
        cb(connected);
    }
}

void phone_sync_on_time_sync(uint32_t epoch_sec)
{
    if (epoch_sec < 1700000000U) {
        return;
    }
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    struct timeval tv = {
        .tv_sec = (time_t)epoch_sec,
        .tv_usec = 0,
    };
    (void)settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "Clock synced from Android: %lu", (unsigned long)epoch_sec);
#endif
    (void)system_config_save_last_epoch(epoch_sec);
    sd_log_service_notify_time_synced();
    wifi_service_notify_ble_time_synced();

    void (*cb)(uint32_t) = NULL;
    lock_ps();
    if (s_has_observer) {
        cb = s_observer.on_time_sync;
    }
    unlock_ps();

    if (cb != NULL) {
        cb(epoch_sec);
    }
}

void phone_sync_on_gps_payload(const char *payload, uint32_t now_ms)
{
    if (payload == NULL || payload[0] == '\0') {
        return;
    }

    char buf[128];
    snprintf(buf, sizeof(buf), "%s", payload);

    char *tok1 = buf;
    char *c1 = strchr(tok1, ',');
    if (c1 == NULL) {
        return;
    }
    *c1 = '\0';

    char *tok2 = c1 + 1;
    char *c2 = strchr(tok2, ',');
    char *tok3 = NULL;
    char *tok4 = NULL;
    char *tok5 = NULL;
    char *tok6 = NULL;
    if (c2 != NULL) {
        *c2 = '\0';
        tok3 = c2 + 1;
        char *c3 = strchr(tok3, ',');
        if (c3 != NULL) {
            *c3 = '\0';
            tok4 = c3 + 1;
            char *c4 = strchr(tok4, ',');
            if (c4 != NULL) {
                *c4 = '\0';
                tok5 = c4 + 1;
                char *c5 = strchr(tok5, ',');
                if (c5 != NULL) {
                    *c5 = '\0';
                    tok6 = c5 + 1;
                }
            }
        }
    }

    double lat = 0.0;
    double lon = 0.0;
    if (!parse_double_token(tok1, &lat) || !parse_double_token(tok2, &lon)) {
        return;
    }
    if (lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0 ||
        (fabs(lat) < 1e-6 && fabs(lon) < 1e-6)) {
        return;
    }

    bool has_speed = false;
    float explicit_speed_kmh = 0.0f;
    if (tok3 != NULL && tok4 != NULL) {
        double v3 = 0.0;
        if (parse_double_token(tok3, &v3) && v3 >= 0.0 && v3 <= (double)PHONE_GPS_MAX_VALID_KMH) {
            explicit_speed_kmh = (float)v3;
            has_speed = true;
        }
    }

    uint16_t parsed_limit_kmh = 0U;
    uint16_t parsed_radar_dist_m = 0U;
    int token_count = 2;
    if (tok3 != NULL) token_count = 3;
    if (tok4 != NULL) token_count = 4;
    if (tok5 != NULL) token_count = 5;
    if (tok6 != NULL) token_count = 6;
    if (tok5 != NULL) {
        double v5 = 0.0;
        if (parse_double_token(tok5, &v5)) {
            long rounded = lround(v5);
            if (rounded >= (long)PHONE_SPEED_LIMIT_MIN_KMH &&
                rounded <= (long)PHONE_SPEED_LIMIT_MAX_KMH) {
                parsed_limit_kmh = (uint16_t)rounded;
            } else if (rounded != 0L) {
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
                if (s_last_r19_warn_ms == 0U || (uint32_t)(now_ms - s_last_r19_warn_ms) >= 30000U) {
                    s_last_r19_warn_ms = now_ms;
                    ESP_LOGW(TAG, "R-19 out-of-range in 0xFF52 payload: '%s'", payload);
                }
#endif
            }
        } else {
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
            if (s_last_r19_warn_ms == 0U || (uint32_t)(now_ms - s_last_r19_warn_ms) >= 30000U) {
                s_last_r19_warn_ms = now_ms;
                ESP_LOGW(TAG, "R-19 parse error in 0xFF52 payload: '%s'", payload);
            }
#endif
        }
    }
    if (parsed_limit_kmh > 0U && tok6 != NULL) {
        double v6 = 0.0;
        if (parse_double_token(tok6, &v6)) {
            long rounded = lround(v6);
            if (rounded >= 1L && rounded <= (long)PHONE_RADAR_DIST_MAX_M) {
                parsed_radar_dist_m = (uint16_t)rounded;
            }
        }
    }

    lock_ps();
    bool first_rx = !s_first_gps_rx_logged;
    s_first_gps_rx_logged = true;
    uint16_t prev_limit = s_speed_limit_kmh;
    bool prev_has_radar = (s_radar_dist_m > 0U);
    bool new_has_radar = (parsed_radar_dist_m > 0U);
    s_phone_connected = true;
    s_speed_limit_kmh = parsed_limit_kmh;
    s_radar_dist_m = parsed_radar_dist_m;
    if (parsed_limit_kmh > 0U) {
        s_r19_expired_logged = false;
    }
    snprintf(s_lat_str, sizeof(s_lat_str), "%.*s", (int)(sizeof(s_lat_str) - 1U), tok1);
    snprintf(s_lon_str, sizeof(s_lon_str), "%.*s", (int)(sizeof(s_lon_str) - 1U), tok2);
    (void)token_count;
    (void)first_rx;
    (void)prev_limit;
    (void)prev_has_radar;
    (void)new_has_radar;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (first_rx) {
        ESP_LOGI(TAG, "GPS 0xFF52 first rx (tokens=%d): '%s' -> speed_ok=%d limit=%u radar=%um",
                 token_count, payload, (int)has_speed, (unsigned)parsed_limit_kmh, (unsigned)parsed_radar_dist_m);
    } else if (prev_limit != parsed_limit_kmh || prev_has_radar != new_has_radar) {
        ESP_LOGI(TAG, "R-19 updated: %u -> %u km/h (radar=%u m, raw='%s')",
                 (unsigned)prev_limit, (unsigned)parsed_limit_kmh, (unsigned)parsed_radar_dist_m, payload);
    }
#endif

    if (has_speed) {
        s_prev_lat = lat;
        s_prev_lon = lon;
        s_prev_ms = now_ms;
        s_has_prev_pos = true;
        s_last_packet_ms = now_ms;
        s_last_speed_kmh = explicit_speed_kmh;
        s_has_speed_sample = true;
        void (*gps_cb)(const char *, phone_gps_status_t, float) = s_has_observer ? s_observer.on_gps_payload : NULL;
        unlock_ps();
        if (gps_cb != NULL) {
            gps_cb(payload, PHONE_GPS_VALID, explicit_speed_kmh);
        }
        return;
    }

    if (!s_has_prev_pos) {
        s_prev_lat = lat;
        s_prev_lon = lon;
        s_prev_ms = now_ms;
        s_has_prev_pos = true;
        s_last_packet_ms = now_ms;
        void (*gps_cb)(const char *, phone_gps_status_t, float) = s_has_observer ? s_observer.on_gps_payload : NULL;
        unlock_ps();
        if (gps_cb != NULL) {
            gps_cb(payload, PHONE_GPS_CONNECTED_NO_FIX, 0.0f);
        }
        return;
    }

    if (now_ms <= s_prev_ms) {
        unlock_ps();
        return;
    }

    uint32_t dt_ms = now_ms - s_prev_ms;
    if (dt_ms < PHONE_GPS_MIN_DT_MS) {
        unlock_ps();
        return;
    }
    if (dt_ms > PHONE_GPS_MAX_GAP_MS) {
        s_prev_lat = lat;
        s_prev_lon = lon;
        s_prev_ms = now_ms;
        s_last_packet_ms = now_ms;
        s_has_speed_sample = false;
        void (*gps_cb)(const char *, phone_gps_status_t, float) = s_has_observer ? s_observer.on_gps_payload : NULL;
        unlock_ps();
        if (gps_cb != NULL) {
            gps_cb(payload, PHONE_GPS_CONNECTED_NO_FIX, 0.0f);
        }
        return;
    }

    double dist_m = haversine_meters(s_prev_lat, s_prev_lon, lat, lon);
    double calc_kmh = (dist_m / ((double)dt_ms / 1000.0)) * 3.6;

    s_prev_lat = lat;
    s_prev_lon = lon;
    s_prev_ms = now_ms;
    s_last_packet_ms = now_ms;

    if (calc_kmh > (double)PHONE_GPS_MAX_VALID_KMH) {
        unlock_ps();
        return;
    }
    if (dist_m < PHONE_JITTER_DIST_M && calc_kmh < PHONE_JITTER_SPEED_KMH) {
        calc_kmh = 0.0;
    }

    s_last_speed_kmh = (float)calc_kmh;
    s_has_speed_sample = true;
    void (*gps_cb)(const char *, phone_gps_status_t, float) = s_has_observer ? s_observer.on_gps_payload : NULL;
    unlock_ps();
    if (gps_cb != NULL) {
        gps_cb(payload, PHONE_GPS_VALID, (float)calc_kmh);
    }
}

static bool is_gps_fresh_locked(uint32_t now_ms)
{
    if (!s_phone_connected || !s_has_speed_sample || s_last_packet_ms == 0U) {
        return false;
    }
    if (now_ms < s_last_packet_ms) {
        return false;
    }
    return (now_ms - s_last_packet_ms) <= PHONE_GPS_TIMEOUT_MS;
}

phone_gps_status_t phone_sync_get_gps_status(uint32_t now_ms)
{
    lock_ps();
    phone_gps_status_t st;
    if (!s_phone_connected) {
        st = PHONE_GPS_DISCONNECTED;
    } else if (is_gps_fresh_locked(now_ms)) {
        st = PHONE_GPS_VALID;
    } else {
        st = PHONE_GPS_CONNECTED_NO_FIX;
    }
    unlock_ps();
    return st;
}

phone_gps_status_t phone_sync_get_gps_status_now(void)
{
    return phone_sync_get_gps_status(ps_now_ms());
}

bool phone_sync_get_speed(uint32_t now_ms, float *out_kmh)
{
    lock_ps();
    bool ok = is_gps_fresh_locked(now_ms);
    if (out_kmh != NULL) {
        *out_kmh = ok ? s_last_speed_kmh : 0.0f;
    }
    unlock_ps();
    return ok;
}

bool phone_sync_get_speed_now(float *out_kmh)
{
    return phone_sync_get_speed(ps_now_ms(), out_kmh);
}

bool phone_sync_get_speed_limit(uint32_t now_ms, uint16_t *out_limit_kmh, uint16_t *out_radar_dist_m)
{
    lock_ps();
    bool fresh = (s_phone_connected &&
                  s_last_packet_ms != 0U &&
                  now_ms >= s_last_packet_ms &&
                  (now_ms - s_last_packet_ms) <= PHONE_GPS_TIMEOUT_MS &&
                  s_speed_limit_kmh > 0U);
    bool log_exp = false;
    uint16_t exp_limit = 0U;
    if (!fresh && s_phone_connected && s_speed_limit_kmh > 0U && !s_r19_expired_logged &&
        s_last_packet_ms != 0U && now_ms >= s_last_packet_ms &&
        (now_ms - s_last_packet_ms) > PHONE_GPS_TIMEOUT_MS) {
        s_r19_expired_logged = true;
        log_exp = true;
        exp_limit = s_speed_limit_kmh;
    }
    if (out_limit_kmh != NULL) {
        *out_limit_kmh = fresh ? s_speed_limit_kmh : 0U;
    }
    if (out_radar_dist_m != NULL) {
        *out_radar_dist_m = fresh ? s_radar_dist_m : 0U;
    }
    unlock_ps();
    (void)log_exp;
    (void)exp_limit;
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    if (log_exp) {
        ESP_LOGW(TAG, "R-19 expired after GPS timeout (last=%u km/h)", (unsigned)exp_limit);
    }
#endif
    return fresh;
}

bool phone_sync_get_speed_limit_now(uint16_t *out_limit_kmh, uint16_t *out_radar_dist_m)
{
    return phone_sync_get_speed_limit(ps_now_ms(), out_limit_kmh, out_radar_dist_m);
}

bool phone_sync_get_coords(char *lat_out, size_t lat_sz, char *lon_out, size_t lon_sz)
{
    lock_ps();
    bool ok = (s_lat_str[0] != '\0' && s_lon_str[0] != '\0');
    if (lat_out != NULL && lat_sz > 0) {
        snprintf(lat_out, lat_sz, "%s", s_lat_str);
    }
    if (lon_out != NULL && lon_sz > 0) {
        snprintf(lon_out, lon_sz, "%s", s_lon_str);
    }
    unlock_ps();
    return ok;
}

void phone_sync_register_telemetry_provider(phone_sync_telemetry_provider_t provider)
{
    lock_ps();
    s_telemetry_provider = provider;
    unlock_ps();
}

void phone_sync_register_observer(const phone_sync_observer_t *obs)
{
    lock_ps();
    if (obs != NULL) {
        s_observer = *obs;
        s_has_observer = true;
    } else {
        memset(&s_observer, 0, sizeof(s_observer));
        s_has_observer = false;
    }
    unlock_ps();
}

bool phone_sync_notify_obd(const char *csv)
{
    return ble_service_notify_phone_obd(csv);
}

size_t phone_sync_format_wifi_session_payload(const char *mode,
                                              const char *ssid,
                                              const char *pin,
                                              char *out,
                                              size_t out_sz)
{
    if (out == NULL || out_sz == 0U) {
        return 0U;
    }
    if (mode == NULL || mode[0] == '\0' ||
        ssid == NULL || ssid[0] == '\0' ||
        pin == NULL || pin[0] == '\0') {
        int n = snprintf(out, out_sz, "IDLE");
        return (n > 0 && (size_t)n < out_sz) ? (size_t)n : 0U;
    }
    int n = snprintf(out, out_sz, "%s,%s,%s", mode, ssid, pin);
    if (n <= 0 || (size_t)n >= out_sz) {
        out[0] = '\0';
        return 0U;
    }
    return (size_t)n;
}

bool phone_sync_set_wifi_session(const char *mode, const char *ssid, const char *pin)
{
    char payload[64];
    if (phone_sync_format_wifi_session_payload(mode, ssid, pin, payload, sizeof(payload)) == 0U) {
        return false;
    }
    return ble_service_set_phone_wifi_session(payload);
}

void phone_sync_clear_wifi_session(void)
{
    (void)ble_service_set_phone_wifi_session("IDLE");
}

ble_wake_result_t phone_sync_trigger_wake_ex(void)
{
    return ble_service_trigger_phone_app_wake_ex();
}

bool phone_sync_trigger_wake(void)
{
    return (phone_sync_trigger_wake_ex() != BLE_WAKE_FAILED);
}

void phone_sync_reset_for_test(void)
{
    bool was_active = false;
    lock_ps();
    was_active = s_active;
    s_refcount = 0;
    s_boot_hold = false;
    s_active = false;
    s_phone_connected = false;
    s_telemetry_provider = NULL;
    memset(&s_observer, 0, sizeof(s_observer));
    s_has_observer = false;
    reset_gps_state_locked();
    unlock_ps();

    if (was_active) {
        tear_down_ble_unlocked();
    }
}
