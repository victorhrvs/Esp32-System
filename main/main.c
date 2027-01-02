#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "driver/gpio.h"
#if !CONFIG_IDF_TARGET_ESP32C6
#include "driver/rtc_io.h"
#endif
#include "nvs_flash.h"

#include "bsp_button.h"
#include "system_hal.h"
#include "ota_service.h"

#if CONFIG_SYSTEM_HEADLESS_BENCH
#include "supermini_bench.h"

void app_main(void)
{
    supermini_bench_run();
}

#else /* !CONFIG_SYSTEM_HEADLESS_BENCH — Waveshare ESP32-S3-Touch-LCD-1.47 */

#include "esp_lvgl_port.h"
#include "bsp_pins.h"
#include "bsp_spi.h"
#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_touch.h"
#include "bsp_battery.h"
#include "bsp_qmi8658.h"
#include "storage_service.h"
#include "sd_log_service.h"
#include "system_config_storage.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "phone_sync.h"
#include "system_config_loader.h"
#include "hid_input.h"
#include "app_manager.h"
#include "shell_ui.h"
#include "screen_power.h"
#include "power_guard.h"
#include "power_telemetry.h"
#include "auto_rotate.h"
#include "app_clock.h"
#include "app_obd2.h"
#include "app_trackpad.h"
#include "app_twitch.h"
#include "app_youtube.h"
#include "esp_lcd_touch_axs5106.h"
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG = "main";

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static esp_lcd_panel_io_handle_t s_io_handle = NULL;
static esp_lcd_panel_handle_t s_panel_handle = NULL;
static esp_lcd_touch_handle_t s_touch_handle = NULL;
static lv_display_t *s_disp = NULL;
static lv_indev_t *s_touch_indev = NULL;
static volatile bool s_touch_indev_disabled = false;

static uint16_t s_boot_rotation = 90U;
static uint16_t s_current_rotation = 90U;
static uint8_t s_brightness = 60U;
static uint8_t s_applied_brightness = 60U;
static uint16_t s_screen_timeout_s = 30U;
static bool s_pre_dim = true;
static uint8_t s_sleep_mode = SCREEN_SLEEP_NONE;
static bool s_has_imu = false;
static bool s_auto_rotation = false;
static bool s_imu_hw_enabled = false;
static app_orientation_t s_orientation_override = APP_ORIENTATION_SYSTEM;
static auto_rotate_state_t s_auto_rotate = {0};
static uint32_t s_last_imu_poll_ms = 0;

static volatile uint32_t s_last_activity_ms = 0;
static volatile bool s_screen_on = true;
static bool s_panel_disp_on = true;

static power_telemetry_t s_pwr_tel;
static char s_pwr_csv_hdr[256];
static char s_pwr_csv_row[320];
static char s_pwr_log_line[256];

static void set_panel_disp_on(bool on)
{
    if (s_panel_handle == NULL || s_panel_disp_on == on) {
        return;
    }
    if (lvgl_port_lock(100)) {
        (void)esp_lcd_panel_disp_on_off(s_panel_handle, on);
        s_panel_disp_on = on;
        lvgl_port_unlock();
    }
}

static void emit_power_telemetry(const char *event_name, uint32_t eval_now_ms)
{
    system_hal_info_t hinfo;
    memset(&hinfo, 0, sizeof(hinfo));
    (void)system_hal_get_info(&hinfo);
    const app_desc_t *active = app_manager_get_active();
    time_t t_now = time(NULL);
    power_telemetry_env_t env = {
        .epoch_sec = (t_now > 0) ? (uint32_t)t_now : 0U,
        .uptime_ms = eval_now_ms,
        .has_battery = hinfo.has_battery,
        .vbat_v = hinfo.battery_voltage_v,
        .charging = hinfo.battery_charging,
        .has_temp = hinfo.has_temp,
        .temp_c = hinfo.chip_temp_c,
        .brightness_pct = s_applied_brightness,
        .panel_on = s_panel_disp_on,
        .app_id = (active != NULL) ? active->id : "none",
    };
    power_telemetry_report_t rep;
    power_telemetry_snapshot(&s_pwr_tel, &env, event_name, &rep);
    if (power_telemetry_format_log_line(&rep, s_pwr_log_line, sizeof(s_pwr_log_line)) > 0U) {
        ESP_LOGI(TAG, "Power: %s", s_pwr_log_line);
    }
    if (s_pwr_csv_hdr[0] != '\0' &&
        power_telemetry_format_csv_row(&rep, s_pwr_csv_row, sizeof(s_pwr_csv_row)) > 0U) {
        sd_log_service_append_power_csv(s_pwr_csv_hdr, s_pwr_csv_row);
    }
}

#define HID_EVT_QUEUE_LEN 16
static QueueHandle_t s_hid_queue = NULL;
static uint8_t s_kbd_prev_keys[6] = {0};
static hid_stick_nav_t s_ble_gp_nav = {0};
static uint16_t s_ble_gp_prev_btns = 0;
static volatile bool s_passkey_show_pending = false;
static volatile bool s_passkey_hide_pending = false;
static volatile uint32_t s_passkey_value = 0;
static uint8_t s_passkey_mac[6] = {0};
static volatile bool s_mouse_dirty = false;
static volatile int32_t s_mouse_acc_dx = 0;
static volatile int32_t s_mouse_acc_dy = 0;
static volatile int32_t s_mouse_acc_wheel = 0;
static volatile uint8_t s_mouse_last_btns = 0;
static volatile bool s_mouse_state_dirty = false;

static void enqueue_hid_action(hid_action_t action, hid_source_t src, bool pressed, bool is_repeat)
{
    if (s_hid_queue == NULL || action == HID_ACTION_NONE) {
        return;
    }
    hid_event_t ev = {
        .action = action,
        .source = src,
        .pressed = pressed,
        .is_repeat = is_repeat,
        .timestamp_ms = now_ms(),
    };
    (void)xQueueSend(s_hid_queue, &ev, 0);
}

static void ble_on_passkey_display(uint32_t passkey, const uint8_t mac[6])
{
    s_passkey_value = passkey;
    if (mac != NULL) {
        memcpy(s_passkey_mac, mac, 6);
    }
    s_passkey_show_pending = true;
}

static void ble_on_passkey_clear(void)
{
    s_passkey_hide_pending = true;
}

static void ble_on_hid_state_changed(void)
{
    s_mouse_state_dirty = true;
}

static void ble_on_hid_report(ble_hid_type_t type,
                              uint16_t report_id,
                              const uint8_t *data,
                              size_t len,
                              const uint8_t mac[6])
{
    (void)report_id;
    (void)mac;
    if (type == BLE_HID_TYPE_KEYBOARD) {
        bool kbd_open = shell_ui_is_keyboard_open();
        char chars[6] = {0};
        int nc = 0;
        if (kbd_open) {
            nc = hid_kbd_parse_chars(data, len, s_kbd_prev_keys, sizeof(s_kbd_prev_keys),
                                     chars, 6);
        }
        hid_action_t acts[6];
        uint8_t curr[6] = {0};
        int n = hid_kbd_parse_report(data, len, s_kbd_prev_keys, sizeof(s_kbd_prev_keys),
                                     acts, 6, curr, sizeof(curr));
        memcpy(s_kbd_prev_keys, curr, sizeof(s_kbd_prev_keys));
        if (kbd_open) {
            for (int i = 0; i < nc; i++) {
                if (s_hid_queue != NULL) {
                    hid_event_t ev = {
                        .action = HID_ACTION_TEXT_CHAR,
                        .source = HID_SRC_KEYBOARD,
                        .pressed = true,
                        .is_repeat = false,
                        .text_char = chars[i],
                        .timestamp_ms = now_ms(),
                    };
                    (void)xQueueSend(s_hid_queue, &ev, 0);
                }
            }
            for (int i = 0; i < n; i++) {
                if (acts[i] == HID_ACTION_UP || acts[i] == HID_ACTION_DOWN ||
                    acts[i] == HID_ACTION_LEFT || acts[i] == HID_ACTION_RIGHT) {
                    enqueue_hid_action(acts[i], HID_SRC_KEYBOARD, true, false);
                }
            }
        } else {
            for (int i = 0; i < n; i++) {
                enqueue_hid_action(acts[i], HID_SRC_KEYBOARD, true, false);
            }
        }
    } else if (type == BLE_HID_TYPE_MOUSE) {
        hid_mouse_state_t ms;
        if (hid_mouse_parse_report(data, len, &ms)) {
            s_mouse_acc_dx += ms.dx;
            s_mouse_acc_dy += ms.dy;
            s_mouse_acc_wheel += ms.wheel;
            s_mouse_last_btns = ms.buttons;
            s_mouse_dirty = true;
        }
    } else if (type == BLE_HID_TYPE_GAMEPAD) {
        uint16_t btns = 0;
        int16_t ax = 0, ay = 0;
        bool u = false, d = false, l = false, r = false;
        if (hid_gamepad_parse_report(data, len, &btns, &ax, &ay, &u, &d, &l, &r)) {
            bool rep = false;
            hid_action_t dir = hid_stick_nav_step(&s_ble_gp_nav, ax, ay, u, d, l, r, now_ms(), &rep);
            if (dir != HID_ACTION_NONE) {
                enqueue_hid_action(dir, HID_SRC_GAMEPAD, true, rep);
            }
            uint16_t rising = (uint16_t)(btns & (uint16_t)(~s_ble_gp_prev_btns));
            s_ble_gp_prev_btns = btns;
            if (rising & (1U << 0)) enqueue_hid_action(HID_ACTION_ENTER, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 1)) enqueue_hid_action(HID_ACTION_ACTION_A, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 2)) enqueue_hid_action(HID_ACTION_BACK, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 3)) enqueue_hid_action(HID_ACTION_ACTION_B, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 4)) enqueue_hid_action(HID_ACTION_PAGE_PREV, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 5)) enqueue_hid_action(HID_ACTION_PAGE_NEXT, HID_SRC_GAMEPAD, true, false);
            if (rising & (1U << 6)) enqueue_hid_action(HID_ACTION_HOME, HID_SRC_GAMEPAD, true, false);
        }
    }
}

static void on_user_activity(void)
{
    s_last_activity_ms = now_ms();
    if (!s_screen_on || s_applied_brightness != s_brightness) {
        s_screen_on = true;
        s_applied_brightness = s_brightness;
        set_panel_disp_on(true);
        bsp_display_set_brightness(s_brightness);
    }
}

static void apply_display_rotation_deg(uint16_t deg)
{
    if (s_disp == NULL || s_panel_handle == NULL) {
        return;
    }
    if (deg == 0U) {
        (void)esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_Y, BSP_LCD_GAP_X);
        lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_270);
    } else if (deg == 180U) {
        (void)esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_Y, BSP_LCD_GAP_X);
        lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_90);
    } else if (deg == 270U) {
        (void)esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_X, BSP_LCD_GAP_Y);
        lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_180);
    } else {
        (void)esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_X, BSP_LCD_GAP_Y);
        lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_0);
    }
}

static uint16_t cb_get_rotation(void)
{
    return s_current_rotation;
}

static bool cb_has_rotation_sensor(void)
{
    return s_has_imu;
}

static bool cb_get_auto_rotation(void)
{
    return (s_has_imu && s_auto_rotation);
}

static void cb_set_auto_rotation(bool enabled)
{
    if (!s_has_imu) {
        s_auto_rotation = false;
        return;
    }
    s_auto_rotation = enabled;
    (void)system_config_save_auto_rotation(enabled);
    auto_rotate_reset(&s_auto_rotate, s_current_rotation);
    bool want_imu = enabled && s_screen_on &&
                    (s_orientation_override == APP_ORIENTATION_SYSTEM) &&
                    !shell_ui_is_keyboard_open();
    bsp_qmi8658_set_enabled(want_imu);
    s_imu_hw_enabled = want_imu;
}

static uint16_t cb_toggle_rotation(void)
{
    if (s_auto_rotation) {
        s_auto_rotation = false;
        (void)system_config_save_auto_rotation(false);
        bsp_qmi8658_set_enabled(false);
        s_imu_hw_enabled = false;
    }
    uint16_t next = (uint16_t)((s_current_rotation + 90U) % 360U);
    s_current_rotation = next;
    (void)system_config_save_rotation(next);
    apply_display_rotation_deg(next);
    auto_rotate_reset(&s_auto_rotate, s_current_rotation);
    on_user_activity();
    return s_current_rotation;
}

static void cb_set_orientation(app_orientation_t orient)
{
    s_orientation_override = orient;
    if (orient == APP_ORIENTATION_PORTRAIT_0) {
        apply_display_rotation_deg(0U);
    } else if (orient == APP_ORIENTATION_PORTRAIT_180) {
        apply_display_rotation_deg(180U);
    } else if (orient == APP_ORIENTATION_LANDSCAPE) {
        apply_display_rotation_deg(90U);
    } else {
        apply_display_rotation_deg(s_current_rotation);
        auto_rotate_reset(&s_auto_rotate, s_current_rotation);
    }
    on_user_activity();
}

static bool cb_get_multitouch(app_multitouch_state_t *out)
{
    if (out == NULL || s_touch_handle == NULL || s_disp == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    uint16_t raw_x[2] = {0, 0};
    uint16_t raw_y[2] = {0, 0};
    uint8_t cnt = esp_lcd_touch_axs5106_poll_points(s_touch_handle, raw_x, raw_y, 8000U);
    if (cnt > 2U) {
        cnt = 2U;
    }
    if (cnt > 0U) {
        on_user_activity();
    }
    out->count = cnt;
    for (uint8_t i = 0; i < cnt; i++) {
        lv_point_t pt = {
            .x = (int32_t)raw_x[i],
            .y = (int32_t)raw_y[i],
        };
        lv_display_rotate_point(s_disp, &pt);
        out->x[i] = (int16_t)pt.x;
        out->y[i] = (int16_t)pt.y;
    }
    return true;
}

static uint8_t cb_get_brightness(void)
{
    return s_brightness;
}

static void cb_set_brightness(uint8_t brightness, bool persist)
{
    s_brightness = system_config_clamp_brightness(brightness);
    if (persist) {
        (void)system_config_save_brightness(s_brightness);
    }
    s_screen_on = true;
    s_applied_brightness = s_brightness;
    set_panel_disp_on(true);
    bsp_display_set_brightness(s_brightness);
    s_last_activity_ms = now_ms();
}

static void cb_display_settings_changed(void)
{
    s_screen_timeout_s = system_config_load_screen_timeout_s(30U);
    s_pre_dim = system_config_load_pre_dim(true);
    s_sleep_mode = system_config_load_sleep_mode(SCREEN_SLEEP_NONE);
    on_user_activity();
}

static void set_touch_indev_enabled(bool enabled)
{
    if (s_touch_indev == NULL) {
        return;
    }
    if (lvgl_port_lock(50)) {
        lv_indev_enable(s_touch_indev, enabled);
        s_touch_indev_disabled = !enabled;
        lvgl_port_unlock();
    }
}

static uint8_t read_raw_touch_count(void)
{
    if (s_touch_handle == NULL) {
        return 0U;
    }
    (void)esp_lcd_touch_read_data(s_touch_handle);
    esp_lcd_touch_point_data_t pt[1];
    uint8_t cnt = 0U;
    (void)esp_lcd_touch_get_data(s_touch_handle, pt, &cnt, 1);
    return cnt;
}

static void log_system_health_telemetry(void)
{
    size_t free_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t min_int = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    size_t max_blk = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    int pwr_hwm = (int)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t));
    int obd_hwm = -1;
    int log_hwm = -1;
    app_obd2_get_stack_hwm(&obd_hwm, &log_hwm);
    ESP_LOGI(TAG, "Health: heap_int=%u B min=%u B max_blk=%u B psram=%u B | stack_free(B) pwr=%d obd=%d log=%d",
             (unsigned)free_int, (unsigned)min_int, (unsigned)max_blk,
             (unsigned)free_psram, pwr_hwm, obd_hwm, log_hwm);
}

static void boot_time_sync_task(void *arg)
{
    (void)arg;
    /* Aguarda estabilizacao inicial antes de anunciar BLE para sync silencioso */
    vTaskDelay(pdMS_TO_TICKS(1500));

    if (!wifi_service_is_time_synced() && !ota_service_is_busy() && !ble_service_hid_mouse_is_active()) {
        ESP_LOGI(TAG, "Boot time sync: advertising BLE 0xFF50 (up to 15s)...");
        bool acquired = phone_sync_acquire();
        uint32_t waited_ms = 0U;
        while (waited_ms < 15000U) {
            if (wifi_service_is_time_synced() || ota_service_is_busy() || ble_service_hid_mouse_is_active()) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(250));
            waited_ms += 250U;
        }
        if (acquired) {
            phone_sync_release();
        }
        if (wifi_service_is_time_synced()) {
            ESP_LOGI(TAG, "Boot time sync: synchronized via BLE");
        }
    }

    if (!wifi_service_is_time_synced() && !ota_service_is_busy() && !wifi_service_is_softap_active()) {
        ESP_LOGI(TAG, "Boot time sync: BLE timeout -> triggering SNTP fallback");
        wifi_service_start_sntp_fallback(0U);
    }

    vTaskDelete(NULL);
}

static void enter_light_sleep_until_wake(void)
{
    if (s_imu_hw_enabled) {
        bsp_qmi8658_set_enabled(false);
        s_imu_hw_enabled = false;
    }
    if (s_applied_brightness != 0U) {
        s_applied_brightness = 0U;
        s_screen_on = false;
        set_touch_indev_enabled(false);
        bsp_display_set_brightness(0U);
    }
    set_panel_disp_on(false);

    /* Aguarda soltura breve para nao acordar instantaneamente */
    uint32_t wait_start = now_ms();
    while (gpio_get_level(BSP_PIN_HOME_BTN) == 0 && (uint32_t)(now_ms() - wait_start) < 300U) {
        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    bool wake_btn = (gpio_get_level(BSP_PIN_HOME_BTN) == 1);
    bool wake_tp = false;
#ifdef BSP_PIN_TP_INT
    wake_tp = (gpio_get_level(BSP_PIN_TP_INT) == 1);
#endif
    if (!wake_btn && !wake_tp) {
        return;
    }

    (void)esp_task_wdt_delete(NULL);
    if (wake_btn) {
        (void)gpio_wakeup_enable(BSP_PIN_HOME_BTN, GPIO_INTR_LOW_LEVEL);
    }
#ifdef BSP_PIN_TP_INT
    if (wake_tp) {
        (void)gpio_wakeup_enable(BSP_PIN_TP_INT, GPIO_INTR_LOW_LEVEL);
    }
#endif
    (void)esp_sleep_enable_gpio_wakeup();
    ESP_LOGI(TAG, "Entering Light Sleep (btn=%d touch=%d)", (int)wake_btn, (int)wake_tp);
    emit_power_telemetry("sleep_enter", now_ms());
    sd_log_service_flush_now(500);
    struct timeval tv0 = {0}, tv1 = {0};
    (void)gettimeofday(&tv0, NULL);
    int64_t t0_us = esp_timer_get_time();
    (void)esp_light_sleep_start();
    int64_t t1_us = esp_timer_get_time();
    (void)gettimeofday(&tv1, NULL);
    uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    int tp_lvl = -1;
#ifdef BSP_PIN_TP_INT
    tp_lvl = gpio_get_level(BSP_PIN_TP_INT);
#endif
    int64_t tv_diff_ms = ((int64_t)(tv1.tv_sec - tv0.tv_sec) * 1000LL) +
                         ((int64_t)(tv1.tv_usec - tv0.tv_usec) / 1000LL);
    uint32_t sleep_ms = 0U;
    if (tv_diff_ms > 0) {
        sleep_ms = (tv_diff_ms > (int64_t)UINT32_MAX) ? UINT32_MAX : (uint32_t)tv_diff_ms;
    } else if (t1_us > t0_us) {
        sleep_ms = (uint32_t)((t1_us - t0_us) / 1000LL);
    }
    power_telemetry_record_light_sleep(&s_pwr_tel, sleep_ms, now_ms());

    if (wake_btn) {
        (void)gpio_wakeup_disable(BSP_PIN_HOME_BTN);
    }
#ifdef BSP_PIN_TP_INT
    if (wake_tp) {
        (void)gpio_wakeup_disable(BSP_PIN_TP_INT);
    }
#endif
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    (void)esp_task_wdt_add(NULL);

    /* Drena clique de despertar no botao BOOT para nao acionar Home */
    uint32_t rel_start = now_ms();
    while (gpio_get_level(BSP_PIN_HOME_BTN) == 0 && (uint32_t)(now_ms() - rel_start) < 400U) {
        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    bsp_button_reset_for_test();
    on_user_activity();
    emit_power_telemetry("sleep_wake", now_ms());
    ESP_LOGI(TAG, "Woke from Light Sleep (causes=0x%08lx, btn=%d, tp=%d, sleep=%lu ms)",
             (unsigned long)wake_causes, gpio_get_level(BSP_PIN_HOME_BTN), tp_lvl,
             (unsigned long)sleep_ms);
}

static void enter_deep_sleep_now(void)
{
    time_t t_now = time(NULL);
    if (t_now >= (time_t)STORAGE_SERVICE_MIN_VALID_EPOCH) {
        (void)system_config_save_last_epoch((uint32_t)t_now);
    }
    if (s_imu_hw_enabled) {
        bsp_qmi8658_set_enabled(false);
        s_imu_hw_enabled = false;
    }
    s_screen_on = false;
    s_applied_brightness = 0U;
    bsp_display_set_brightness(0U);
    set_panel_disp_on(false);

#if CONFIG_IDF_TARGET_ESP32C6
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    ESP_LOGI(TAG, "Entering Deep Sleep on ESP32-C6 (press physical RESET to wake)");
#else
    (void)rtc_gpio_pullup_en(BSP_PIN_HOME_BTN);
    (void)rtc_gpio_pulldown_dis(BSP_PIN_HOME_BTN);
    (void)esp_sleep_enable_ext0_wakeup(BSP_PIN_HOME_BTN, 0);
    ESP_LOGI(TAG, "Entering Deep Sleep (press BOOT to wake)");
#endif
    emit_power_telemetry("deep_sleep", now_ms());
    sd_log_service_flush_now(500);
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
}

static void screen_power_task(void *arg)
{
    (void)arg;
    (void)esp_task_wdt_add(NULL);
    uint32_t boot_t = now_ms();
    uint32_t next_telemetry_ms = boot_t + 15000U;
    uint32_t next_guard_poll_ms = boot_t + 3000U;
    power_guard_state_t pwr_guard;
    power_guard_init(&pwr_guard);
    power_guard_output_t guard_out = { .max_brightness_pct = 100U };
    bool prev_low_bat_warn = false;
    bool prev_thermal_warn = false;
    uint32_t touch_wait_release_ms = 0U;
    bool prev_keep_on = false;
    bool keep_on_inited = false;
    bool boot_pwr_logged = false;
    bool chg_inited = false;
    bool prev_charging = false;
    char prev_app_id[24] = "none";

#if CONFIG_IDF_TARGET_ESP32C6
    power_telemetry_init(&s_pwr_tel, POWER_TELEMETRY_BOARD_C6, boot_t);
#else
    power_telemetry_init(&s_pwr_tel, POWER_TELEMETRY_BOARD_S3, boot_t);
#endif
    (void)power_telemetry_csv_header(s_pwr_csv_hdr, sizeof(s_pwr_csv_hdr));

    while (true) {
        uint32_t t = now_ms();

        /* UC-SYS-01: acorda no toque bruto mantendo lv_indev bloqueado ate soltar o dedo */
        if (!s_screen_on && s_touch_handle != NULL) {
            if (read_raw_touch_count() > 0U) {
                touch_wait_release_ms = t;
                on_user_activity();
                ESP_LOGI(TAG, "Touch wake (ghost-touch guarded)");
            }
        } else if (s_screen_on && s_touch_indev_disabled) {
            uint8_t cnt = read_raw_touch_count();
            if (cnt == 0U || (uint32_t)(t - touch_wait_release_ms) >= 2000U) {
                set_touch_indev_enabled(true);
            }
        }

        if (bsp_button_poll_home_short_press(t)) {
            ESP_LOGI(TAG, "BOOT/Home short press -> Launcher");
            on_user_activity();
            if (lvgl_port_lock(100)) {
                shell_ui_handle_home_button();
                lvgl_port_unlock();
            }
        }

        if (lvgl_port_lock(50)) {
            if (s_passkey_hide_pending) {
                s_passkey_hide_pending = false;
                shell_ui_hide_passkey_popup();
            }
            if (s_passkey_show_pending) {
                s_passkey_show_pending = false;
                shell_ui_show_passkey_popup(s_passkey_value, s_passkey_mac);
            }
            if (s_mouse_state_dirty) {
                s_mouse_state_dirty = false;
                shell_ui_set_mouse_visible(ble_service_is_mouse_connected());
            }
            if (s_mouse_dirty) {
                s_mouse_dirty = false;
                int16_t dx = (int16_t)s_mouse_acc_dx;
                int16_t dy = (int16_t)s_mouse_acc_dy;
                int8_t wh = (int8_t)s_mouse_acc_wheel;
                uint8_t bt = s_mouse_last_btns;
                s_mouse_acc_dx = 0;
                s_mouse_acc_dy = 0;
                s_mouse_acc_wheel = 0;
                shell_ui_handle_mouse_report(dx, dy, wh, bt);
            }
            hid_event_t ev;
            while (s_hid_queue != NULL && xQueueReceive(s_hid_queue, &ev, 0) == pdTRUE) {
                shell_ui_handle_hid_event(&ev);
            }
            app_manager_poll_triggers();
            lvgl_port_unlock();
        }

        ble_service_tick(now_ms());
        ota_service_tick(now_ms());

        bool keep_on = app_manager_wants_keep_screen_on() || shell_ui_wants_keep_screen_on();
        const app_desc_t *active_app = app_manager_get_active();
        bool has_active_app = (active_app != NULL);
        const char *app_name = has_active_app ? active_app->id : "none";
        if (!keep_on_inited || keep_on != prev_keep_on) {
            keep_on_inited = true;
            prev_keep_on = keep_on;
            ESP_LOGI(TAG, "keep_screen_on -> %d (app=%s car_state=%d)",
                     (int)keep_on, app_name, (int)app_obd2_get_car_state());
        }
        bool radios_busy = ble_service_is_active() || wifi_service_is_active() ||
                           ota_service_is_busy() || ota_service_is_log_active() ||
                           ota_service_is_sd_log_session_active();
        uint32_t last_act = s_last_activity_ms;
        uint32_t eval_now = now_ms();

        if ((int32_t)(eval_now - next_guard_poll_ms) >= 0) {
            next_guard_poll_ms = eval_now + 2000U;
            system_hal_info_t hinfo;
            if (system_hal_get_info(&hinfo)) {
                if (!boot_pwr_logged) {
                    boot_pwr_logged = true;
                    chg_inited = true;
                    prev_charging = hinfo.battery_charging;
                    snprintf(prev_app_id, sizeof(prev_app_id), "%s", app_name);
                    emit_power_telemetry("boot", eval_now);
                } else if (chg_inited && hinfo.battery_charging != prev_charging) {
                    prev_charging = hinfo.battery_charging;
                    emit_power_telemetry("chg_change", eval_now);
                }
                power_guard_input_t gin = {
                    .now_ms = eval_now,
                    .has_battery = hinfo.has_battery,
                    .battery_voltage_v = hinfo.battery_voltage_v,
                    .battery_charging = hinfo.battery_charging,
                    .has_temp = hinfo.has_temp,
                    .chip_temp_c = hinfo.chip_temp_c,
                    .ota_busy = ota_service_is_busy(),
                };
                power_guard_step(&pwr_guard, &gin, &guard_out);
                if (guard_out.low_bat_warn != prev_low_bat_warn) {
                    prev_low_bat_warn = guard_out.low_bat_warn;
                    ESP_LOGW(TAG, "Low battery guard -> %d (vbat=%.2fV, cap=%u%%)",
                             (int)guard_out.low_bat_warn,
                             (double)hinfo.battery_voltage_v,
                             (unsigned)guard_out.max_brightness_pct);
                }
                if (guard_out.thermal_warn != prev_thermal_warn) {
                    prev_thermal_warn = guard_out.thermal_warn;
                    ESP_LOGW(TAG, "Thermal guard -> %d (temp=%.1fC, cap=%u%%)",
                             (int)guard_out.thermal_warn,
                             (double)hinfo.chip_temp_c,
                             (unsigned)guard_out.max_brightness_pct);
                }
                if (guard_out.request_deep_sleep) {
                    const char *reason_str = (guard_out.shutdown_reason == POWER_GUARD_SHUTDOWN_OVER_TEMP)
                                                 ? "over_temp"
                                                 : "low_battery";
                    ESP_LOGE(TAG, "Safety shutdown -> Deep Sleep (reason=%s, vbat=%.2fV, temp=%.1fC)",
                             reason_str, (double)hinfo.battery_voltage_v, (double)hinfo.chip_temp_c);
                    if (lvgl_port_lock(200)) {
                        app_manager_stop_active();
                        lvgl_port_unlock();
                    }
                    enter_deep_sleep_now();
                }
            }
        }

        uint8_t eff_brightness = (s_brightness > guard_out.max_brightness_pct)
                                     ? guard_out.max_brightness_pct
                                     : s_brightness;
        screen_power_input_t pwr_in = {
            .now_ms = eval_now,
            .last_activity_ms = last_act,
            .timeout_ms = (uint32_t)s_screen_timeout_s * 1000U,
            .pre_dim_enabled = s_pre_dim,
            .sleep_mode = (screen_sleep_mode_t)s_sleep_mode,
            .configured_brightness = eff_brightness,
            .keep_screen_on = keep_on,
            .has_active_app = has_active_app,
            .radios_busy = radios_busy,
            .is_currently_on = s_screen_on,
        };
        screen_power_output_t pwr_out = {0};
        screen_power_step(&pwr_in, &pwr_out);

        if (pwr_out.target_brightness != s_applied_brightness) {
            bool was_on = s_screen_on;
            uint8_t prev_bright = s_applied_brightness;
            s_applied_brightness = pwr_out.target_brightness;
            s_screen_on = (pwr_out.target_brightness > 0U);
            if (!s_screen_on) {
                set_touch_indev_enabled(false);
                bsp_display_set_brightness(0U);
                set_panel_disp_on(false);
            } else {
                if (!was_on) {
                    touch_wait_release_ms = eval_now;
                }
                set_panel_disp_on(true);
                bsp_display_set_brightness(s_applied_brightness);
            }
            if (was_on != s_screen_on || s_applied_brightness != eff_brightness) {
                uint32_t idle_ms = (eval_now >= last_act) ? (uint32_t)(eval_now - last_act) : 0U;
                ESP_LOGI(TAG, "Backlight -> %s (bright=%u->%u act=%d idle=%lu/%lu ms keep_on=%d app=%s radios=%d sleep_md=%u)",
                         s_screen_on ? ((s_applied_brightness < eff_brightness) ? "DIM" : "ON") : "OFF",
                         (unsigned)prev_bright, (unsigned)s_applied_brightness,
                         (int)pwr_out.action, (unsigned long)idle_ms, (unsigned long)pwr_in.timeout_ms,
                         (int)keep_on, app_name, (int)radios_busy, (unsigned)s_sleep_mode);
            }
        }

        if (pwr_out.action == SCREEN_POWER_ACT_LIGHT_SLEEP) {
            enter_light_sleep_until_wake();
        } else if (pwr_out.action == SCREEN_POWER_ACT_DEEP_SLEEP) {
            enter_deep_sleep_now();
        }

        bool want_imu = s_has_imu && s_auto_rotation && s_screen_on &&
                        (s_orientation_override == APP_ORIENTATION_SYSTEM) &&
                        !shell_ui_is_keyboard_open();
        if (want_imu != s_imu_hw_enabled) {
            bsp_qmi8658_set_enabled(want_imu);
            s_imu_hw_enabled = want_imu;
            if (want_imu) {
                auto_rotate_reset(&s_auto_rotate, s_current_rotation);
                s_last_imu_poll_ms = eval_now;
            }
        }
        if (want_imu && (uint32_t)(eval_now - s_last_imu_poll_ms) >= 100U) {
            s_last_imu_poll_ms = eval_now;
            float ax = 0.0f, ay = 0.0f, az = 0.0f;
            if (bsp_qmi8658_read_accel_g(&ax, &ay, &az)) {
                uint16_t new_deg = s_current_rotation;
                if (auto_rotate_step(&s_auto_rotate, ax, ay, az, eval_now, &new_deg)) {
                    if (lvgl_port_lock(100)) {
                        if (s_auto_rotation &&
                            s_orientation_override == APP_ORIENTATION_SYSTEM &&
                            !shell_ui_is_keyboard_open()) {
                            uint16_t prev_deg = s_current_rotation;
                            s_current_rotation = new_deg;
                            apply_display_rotation_deg(new_deg);
                            shell_ui_on_rotation_changed();
                            ESP_LOGI(TAG, "Auto-rotate: %u -> %u deg (ax=%.2f ay=%.2f az=%.2f)",
                                     (unsigned)prev_deg, (unsigned)new_deg, ax, ay, az);
                        }
                        lvgl_port_unlock();
                    }
                }
            }
        }

        power_telemetry_sample_t ps = {
            .now_ms = eval_now,
            .panel_on = s_panel_disp_on,
            .brightness_pct = s_applied_brightness,
            .wifi_sta_active = wifi_service_is_active() && !wifi_service_is_softap_active(),
            .wifi_ap_active = wifi_service_is_softap_active(),
            .ble_active = ble_service_is_active(),
            .imu_active = s_imu_hw_enabled,
            .sd_flush_ms_total = sd_log_service_get_flush_time_ms(),
        };
        power_telemetry_accumulate(&s_pwr_tel, &ps);

        if (boot_pwr_logged && strcmp(prev_app_id, app_name) != 0) {
            snprintf(prev_app_id, sizeof(prev_app_id), "%s", app_name);
            emit_power_telemetry("app_change", eval_now);
        }

        if ((int32_t)(eval_now - next_telemetry_ms) >= 0) {
            log_system_health_telemetry();
            emit_power_telemetry("periodic", eval_now);
            next_telemetry_ms = eval_now + 60000U;
        }

        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void app_main(void)
{
#if CONFIG_IDF_TARGET_ESP32C6
    ESP_LOGI(TAG, "Booting Waveshare ESP32-C6-Touch-LCD-1.47 Modular System");
#else
    ESP_LOGI(TAG, "Booting Waveshare ESP32-S3-Touch-LCD-1.47 Modular System");
#endif
    esp_reset_reason_t rr = esp_reset_reason();
    ESP_LOGI(TAG, "Last reset reason: %s (%d)", system_hal_reset_reason_to_str((int)rr), (int)rr);

    (void)setenv("TZ", SYS_TIMEZONE, 1);
    tzset();

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* Se houve OTA com -Monitor, arma captura de logs do boot (one-shot, apaga NVS ja) */
    bool has_post_ota_log = ota_service_boot_prepare_log_capture();
    /* Se Logs no SD estiver ativo em NVS, arma tee de vprintf antes de montar SD */
    (void)sd_log_service_boot_init();

    s_boot_rotation = 90U;
    s_current_rotation = system_config_load_rotation(90U);
    s_brightness = system_config_load_brightness(60U);
    s_applied_brightness = s_brightness;
    s_screen_timeout_s = system_config_load_screen_timeout_s(30U);
    s_pre_dim = system_config_load_pre_dim(true);
    s_sleep_mode = system_config_load_sleep_mode(SCREEN_SLEEP_NONE);

    bsp_spi_init();
    i2c_master_bus_handle_t i2c_bus = bsp_i2c_init();
    bsp_display_init(&s_io_handle, &s_panel_handle, BSP_LCD_V_RES * BSP_LCD_H_RES * 2);
    bsp_display_brightness_init();
    bsp_display_set_brightness(s_brightness);
    bsp_touch_init(&s_touch_handle, i2c_bus, BSP_LCD_H_RES, BSP_LCD_V_RES, s_boot_rotation);
    s_has_imu = bsp_qmi8658_init(i2c_bus);
    s_auto_rotation = s_has_imu && system_config_load_auto_rotation(false);
    auto_rotate_init(&s_auto_rotate, s_current_rotation, AUTO_ROTATE_DEFAULT_DEBOUNCE_MS);
    bsp_qmi8658_set_enabled(s_auto_rotation);
    s_imu_hw_enabled = s_auto_rotation;
    (void)storage_service_sdcard_init();
    (void)storage_service_restore_offline_clock();
    sd_log_service_on_sd_ready();
    bsp_battery_init();
    bsp_button_init();
    system_hal_init();

    const lvgl_port_cfg_t lvgl_cfg = {
        .task_priority = 4,
        .task_stack = 8192,
        .task_affinity = -1,
        .task_max_sleep_ms = 30,
        .timer_period_ms = 5,
    };
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

#if CONFIG_IDF_TARGET_ESP32C6
    #define MAIN_LVGL_BUF_LINES 20
#else
    #define MAIN_LVGL_BUF_LINES 43
#endif
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_io_handle,
        .panel_handle = s_panel_handle,
        .buffer_size = BSP_LCD_V_RES * MAIN_LVGL_BUF_LINES,
        .double_buffer = true,
        .hres = BSP_LCD_V_RES,
        .vres = BSP_LCD_H_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565_SWAPPED,
        .rotation = {
            .swap_xy = true,
            .mirror_x = (s_boot_rotation == 90U),
            .mirror_y = (s_boot_rotation == 270U),
        },
        .flags = {
            .buff_dma = true,
            .swap_bytes = false,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel_handle, BSP_LCD_GAP_X, BSP_LCD_GAP_Y));

    if (s_touch_handle != NULL) {
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = s_disp,
            .handle = s_touch_handle,
        };
        s_touch_indev = lvgl_port_add_touch(&touch_cfg);
    }

    s_last_activity_ms = now_ms();

    s_hid_queue = xQueueCreate(HID_EVT_QUEUE_LEN, sizeof(hid_event_t));
    hid_stick_nav_reset(&s_ble_gp_nav);
    ble_service_callbacks_t ble_cbs = {
        .on_passkey_display = ble_on_passkey_display,
        .on_passkey_clear = ble_on_passkey_clear,
        .on_hid_report = ble_on_hid_report,
        .on_hid_state_changed = ble_on_hid_state_changed,
    };
    ble_service_register_callbacks(&ble_cbs);

    if (lvgl_port_lock(1000)) {
        apply_display_rotation_deg(s_current_rotation);
        shell_ui_config_t ui_cfg = {
            .get_rotation = cb_get_rotation,
            .on_toggle_rotation = cb_toggle_rotation,
            .has_rotation_sensor = cb_has_rotation_sensor,
            .get_auto_rotation = cb_get_auto_rotation,
            .set_auto_rotation = cb_set_auto_rotation,
            .get_brightness = cb_get_brightness,
            .on_set_brightness = cb_set_brightness,
            .on_display_settings_changed = cb_display_settings_changed,
            .on_user_activity = on_user_activity,
            .on_set_orientation = cb_set_orientation,
            .get_multitouch = cb_get_multitouch,
        };
        shell_ui_init(&ui_cfg);

        /* Registra aplicativos disponíveis (nenhum é iniciado no boot) */
        (void)app_manager_register(app_obd2_get_desc());
        (void)app_manager_register(app_trackpad_get_desc());
        (void)app_manager_register(app_clock_get_desc());
        (void)app_manager_register(app_twitch_get_desc());
        (void)app_manager_register(app_youtube_get_desc());
        shell_ui_refresh_launcher();
        lvgl_port_unlock();
    }

    if (xTaskCreate(screen_power_task, "screen_power", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create screen_power task");
    }

    /* Confirma boot valido apenas apos display, touch, LVGL, shell_ui e task principal subirem */
    (void)esp_ota_mark_app_valid_cancel_rollback();

    /* So inicializa BLE se Auto-reconectar HID estiver ativo E houver dispositivo pareado */
    (void)ble_service_boot_auto_reconnect();
    /* So inicializa servidor GATT Android no boot se toggle estiver ativo em Configuracoes */
    (void)phone_sync_boot_init();

    if (has_post_ota_log) {
        (void)ota_service_boot_start_pending_log_server();
    } else if (xTaskCreate(boot_time_sync_task, "boot_tsync", 4096, NULL, 2, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Failed to create boot_tsync task");
    }
}

#endif /* CONFIG_SYSTEM_HEADLESS_BENCH */
