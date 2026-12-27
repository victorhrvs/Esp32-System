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
#include "nvs_flash.h"

#include "bsp_button.h"
#include "system_hal.h"
#include "ota_service.h"

#if !CONFIG_SYSTEM_HEADLESS_BENCH
#include "esp_lvgl_port.h"
#include "bsp_pins.h"
#include "bsp_spi.h"
#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_touch.h"
#include "bsp_battery.h"
#include "storage_service.h"
#include "system_config_storage.h"
#include "ble_service.h"
#include "phone_sync.h"
#include "system_config_loader.h"
#include "hid_input.h"
#include "app_manager.h"
#include "shell_ui.h"
#include "screen_power.h"
#include "app_example.h"
#include "app_obd2.h"
#include "app_trackpad.h"
#include "esp_lcd_touch_axs5106.h"
#include <stdlib.h>
#include <time.h>
#endif

static const char *TAG = "main";

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

#if CONFIG_SYSTEM_HEADLESS_BENCH

static const char *bench_state_name(ota_state_t st)
{
    switch (st) {
        case OTA_STATE_READY:      return "READY";
        case OTA_STATE_UPLOADING:  return "UPLOADING";
        case OTA_STATE_SUCCESS:    return "SUCCESS";
        case OTA_STATE_ERROR:      return "ERROR";
        case OTA_STATE_LOCKED:     return "LOCKED";
        case OTA_STATE_EXPIRED:    return "EXPIRED";
        case OTA_STATE_LOG_ACTIVE: return "LOG_ACTIVE";
        default:                   return "IDLE";
    }
}

static void bench_print_creds(const char *mode_label)
{
    ota_status_t st;
    ota_service_get_status(&st);
    const char *ip = (st.creds.ip[0] != '\0') ? st.creds.ip : OTA_SOFTAP_IP;
    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, " [SUPERMINI BENCH] %s", mode_label);
    ESP_LOGI(TAG, " SSID  : %s", st.creds.ssid);
    ESP_LOGI(TAG, " PASS  : %s", st.creds.password);
    ESP_LOGI(TAG, " PIN   : %s", st.creds.pin);
    ESP_LOGI(TAG, " URL   : http://%s", ip);
    ESP_LOGI(TAG, " CLI   : .\\tools\\ota.ps1 -SuperMini -Ssid \"%s\" -Pass \"%s\" -Pin \"%s\"",
             st.creds.ssid, st.creds.password, st.creds.pin);
    ESP_LOGI(TAG, "================================================");
}

static void bench_task(void *arg)
{
    (void)arg;
    (void)esp_task_wdt_add(NULL);

    ota_state_t last_state = OTA_STATE_IDLE;
    uint8_t last_pct_bucket = 255U;

    while (true) {
        uint32_t t = now_ms();
        ota_service_tick(t);

        if (bsp_button_poll_home_short_press(t)) {
            if (ota_service_is_busy()) {
                ESP_LOGW(TAG, "BOOT ignored while OTA flash write is in progress");
            } else if (ota_service_is_log_active()) {
                ESP_LOGI(TAG, "BOOT pressed -> stopping Wi-Fi logs and starting OTA session");
                ota_service_stop_log_session();
                if (ota_service_start_ota()) {
                    bench_print_creds("OTA SoftAP READY (via BOOT)");
                }
            } else {
                ota_status_t cur;
                ota_service_get_status(&cur);
                if (cur.state == OTA_STATE_READY) {
                    ESP_LOGI(TAG, "BOOT pressed -> stopping OTA session (press again to restart)");
                    ota_service_stop_ota();
                } else {
                    ESP_LOGI(TAG, "BOOT pressed -> starting new OTA session");
                    if (ota_service_start_ota()) {
                        bench_print_creds("OTA SoftAP READY (via BOOT)");
                    }
                }
            }
        }

        ota_status_t st;
        ota_service_get_status(&st);
        if (st.state != last_state) {
            ESP_LOGI(TAG, "OTA state: %s -> %s (%s)",
                     bench_state_name(last_state),
                     bench_state_name(st.state),
                     st.message);
            last_state = st.state;
            last_pct_bucket = 255U;
        } else if (st.state == OTA_STATE_UPLOADING) {
            uint8_t bucket = (uint8_t)(st.progress_pct / 10U);
            if (bucket != last_pct_bucket) {
                last_pct_bucket = bucket;
                ESP_LOGI(TAG, "OTA progress: %u%% (%u / %u KB)",
                         (unsigned)st.progress_pct,
                         (unsigned)(st.bytes_written / 1024U),
                         (unsigned)(st.total_bytes / 1024U));
            }
        }

        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void app_main(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "Booting ESP32-S3 SuperMini HEADLESS BENCH mode");
    ESP_LOGI(TAG, "Running partition: %s @ 0x%lx (size=%lu KB) | project=%s ver=%s",
             running != NULL ? running->label : "unknown",
             running != NULL ? (unsigned long)running->address : 0UL,
             running != NULL ? (unsigned long)(running->size / 1024U) : 0UL,
             desc->project_name,
             desc->version);

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    bool has_post_ota_log = ota_service_boot_prepare_log_capture();
    bsp_button_init();
    system_hal_init();

    (void)esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "OTA rollback cancelled (running=%s)",
             running != NULL ? running->label : "unknown");

    if (has_post_ota_log) {
        if (ota_service_boot_start_pending_log_server()) {
            bench_print_creds("POST-OTA WIFI LOGS ACTIVE (press BOOT to enter OTA)");
        } else {
            ESP_LOGE(TAG, "Failed to start post-OTA Wi-Fi log server");
        }
    } else {
        if (ota_service_start_ota()) {
            bench_print_creds("OTA SoftAP READY (press BOOT to stop/restart)");
        } else {
            ota_status_t st;
            ota_service_get_status(&st);
            ESP_LOGE(TAG, "Failed to start OTA SoftAP: %s", st.message);
        }
    }

    if (xTaskCreate(bench_task, "bench_task", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create bench_task");
    }
}

#else /* !CONFIG_SYSTEM_HEADLESS_BENCH — Waveshare ESP32-S3-Touch-LCD-1.47 */

static esp_lcd_panel_io_handle_t s_io_handle = NULL;
static esp_lcd_panel_handle_t s_panel_handle = NULL;
static esp_lcd_touch_handle_t s_touch_handle = NULL;
static lv_display_t *s_disp = NULL;

static uint16_t s_boot_rotation = 90U;
static uint16_t s_current_rotation = 90U;
static uint8_t s_brightness = 60U;

static volatile uint32_t s_last_activity_ms = 0;
static volatile bool s_screen_on = true;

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
        hid_action_t acts[6];
        uint8_t curr[6] = {0};
        int n = hid_kbd_parse_report(data, len, s_kbd_prev_keys, sizeof(s_kbd_prev_keys),
                                     acts, 6, curr, sizeof(curr));
        memcpy(s_kbd_prev_keys, curr, sizeof(s_kbd_prev_keys));
        for (int i = 0; i < n; i++) {
            enqueue_hid_action(acts[i], HID_SRC_KEYBOARD, true, false);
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
    if (!s_screen_on) {
        s_screen_on = true;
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

static uint16_t cb_toggle_rotation(void)
{
    uint16_t next = (uint16_t)((s_current_rotation + 90U) % 360U);
    s_current_rotation = next;
    (void)system_config_save_rotation(next);
    apply_display_rotation_deg(next);
    on_user_activity();
    return s_current_rotation;
}

static void cb_set_orientation(app_orientation_t orient)
{
    if (orient == APP_ORIENTATION_PORTRAIT_0) {
        apply_display_rotation_deg(0U);
    } else if (orient == APP_ORIENTATION_PORTRAIT_180) {
        apply_display_rotation_deg(180U);
    } else if (orient == APP_ORIENTATION_LANDSCAPE) {
        apply_display_rotation_deg(90U);
    } else {
        apply_display_rotation_deg(s_current_rotation);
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
    uint8_t cnt = esp_lcd_touch_axs5106_get_last_points(s_touch_handle, raw_x, raw_y);
    if (cnt > 2U) {
        cnt = 2U;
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

static void cb_set_brightness(uint8_t brightness)
{
    s_brightness = system_config_clamp_brightness(brightness);
    (void)system_config_save_brightness(s_brightness);
    if (s_screen_on) {
        bsp_display_set_brightness(s_brightness);
    }
    on_user_activity();
}

static void screen_power_task(void *arg)
{
    (void)arg;
    (void)esp_task_wdt_add(NULL);

    while (true) {
        uint32_t t = now_ms();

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

        ble_service_tick(t);
        ota_service_tick(t);

        bool keep_on = app_manager_wants_keep_screen_on() || shell_ui_wants_keep_screen_on();
        bool desired = screen_power_evaluate(t,
                                             s_last_activity_ms,
                                             SCREEN_POWER_DEFAULT_TIMEOUT_MS,
                                             keep_on,
                                             s_screen_on);
        if (desired != s_screen_on) {
            s_screen_on = desired;
            bsp_display_set_brightness(desired ? s_brightness : 0U);
            ESP_LOGI(TAG, "Backlight -> %s", desired ? "ON" : "OFF");
        }

        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Booting Waveshare ESP32-S3-Touch-LCD-1.47 Modular System");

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

    s_boot_rotation = 90U;
    s_current_rotation = system_config_load_rotation(90U);
    s_brightness = system_config_load_brightness(60U);

    bsp_spi_init();
    i2c_master_bus_handle_t i2c_bus = bsp_i2c_init();
    bsp_display_init(&s_io_handle, &s_panel_handle, BSP_LCD_V_RES * BSP_LCD_H_RES * 2);
    bsp_display_brightness_init();
    bsp_display_set_brightness(s_brightness);
    bsp_touch_init(&s_touch_handle, i2c_bus, BSP_LCD_H_RES, BSP_LCD_V_RES, s_boot_rotation);
    (void)storage_service_sdcard_init();
    bsp_battery_init();
    bsp_button_init();
    system_hal_init();

    const lvgl_port_cfg_t lvgl_cfg = {
        .task_priority = 4,
        .task_stack = 8192,
        .task_affinity = -1,
        .task_max_sleep_ms = 5,
        .timer_period_ms = 1,
    };
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_io_handle,
        .panel_handle = s_panel_handle,
        .buffer_size = BSP_LCD_V_RES * 43,
        .double_buffer = true,
        .hres = BSP_LCD_V_RES,
        .vres = BSP_LCD_H_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565_SWAPPED,
        .rotation = {
            .swap_xy = true,
            .mirror_x = (s_boot_rotation == 270U),
            .mirror_y = (s_boot_rotation == 90U),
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
        (void)lvgl_port_add_touch(&touch_cfg);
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
            .get_brightness = cb_get_brightness,
            .on_set_brightness = cb_set_brightness,
            .on_user_activity = on_user_activity,
            .on_set_orientation = cb_set_orientation,
            .get_multitouch = cb_get_multitouch,
        };
        shell_ui_init(&ui_cfg);

        /* Registra aplicativos disponíveis (nenhum é iniciado no boot) */
        (void)app_manager_register(app_obd2_get_desc());
        (void)app_manager_register(app_trackpad_get_desc());
        (void)app_manager_register(app_example_get_desc());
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
    }
}

#endif /* CONFIG_SYSTEM_HEADLESS_BENCH */
