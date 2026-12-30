#include "pc_mocks.h"
#include "pc_display.h"
#include "pc_mem_tracker.h"
#include "system_hal.h"
#include "system_config_storage.h"
#include "app_manager.h"
#include "shell_ui.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"

#include <stdio.h>

static lv_display_t *s_disp = NULL;
static uint16_t s_cur_rot = 90U;
static bool s_has_rot_sensor = true;
static bool s_auto_rot = false;
static uint8_t s_brightness = 65U;
static bool s_battery_charging = false;
static bool s_trigger_pending = false;

bool lvgl_port_lock(uint32_t timeout_ms) { (void)timeout_ms; return true; }
void lvgl_port_unlock(void) {}
void pc_critical_enter(void) {}
void pc_critical_exit(void) {}

BaseType_t xTaskCreate(TaskFunction_t task_fn, const char *name, uint32_t stack_depth,
                       void *parameters, UBaseType_t priority, TaskHandle_t *created_task)
{
    (void)task_fn; (void)name; (void)stack_depth; (void)parameters; (void)priority; (void)created_task;
    return pdPASS;
}
void vTaskDelete(TaskHandle_t task_to_delete) { (void)task_to_delete; }
void vTaskDelay(TickType_t ticks_to_delay) { (void)ticks_to_delay; }

static bool mock_sys_hal_provider(system_hal_info_t *out)
{
    pc_mem_stats_t mem;
    pc_mem_get_stats(&mem, ble_service_is_active(), wifi_service_is_active());

    snprintf(out->chip_name, sizeof(out->chip_name), "ESP32-S3 (Sim)");
    out->cpu_freq_mhz = 240;
    out->has_temp = true;
    out->chip_temp_c = 40.2f;
    out->ram_free_bytes = (uint32_t)mem.internal_free_bytes;
    out->ram_total_bytes = (uint32_t)mem.internal_total_bytes;
    out->psram_free_bytes = (uint32_t)mem.psram_free_bytes;
    out->psram_total_bytes = (uint32_t)mem.psram_total_bytes;
    out->flash_free_bytes = 3200U * 1024U;
    out->flash_total_bytes = 4096U * 1024U;
    out->sd_mounted = true;
    out->sd_free_bytes = 24ULL * 1024ULL * 1024ULL * 1024ULL;
    out->sd_total_bytes = 32ULL * 1024ULL * 1024ULL * 1024ULL;
    out->has_battery = true;
    out->battery_voltage_v = 4.12f;
    out->battery_charging = s_battery_charging;
    snprintf(out->reset_reason_str, sizeof(out->reset_reason_str), "POWERON");
    return true;
}

static bool mock_trigger_fn(void *ctx)
{
    (void)ctx;
    if (s_trigger_pending) {
        s_trigger_pending = false;
        return true;
    }
    return false;
}

void pc_mocks_init(lv_display_t *disp)
{
    s_disp = disp;
    (void)s_disp;
    s_cur_rot = system_config_load_rotation(90U);
    s_auto_rot = s_has_rot_sensor && system_config_load_auto_rotation(false);
    s_brightness = system_config_load_brightness(65U);
    system_hal_set_provider(mock_sys_hal_provider);
    if (s_cur_rot != 90U) {
        (void)pc_display_set_rotation_deg(s_cur_rot);
        shell_ui_on_rotation_changed();
    }

    app_trigger_t trig = {
        .name = "sim_key_t",
        .app_id = "app_clock",
        .should_activate = mock_trigger_fn,
        .auto_switch = true,
    };
    (void)app_manager_register_trigger(&trig);
}

uint16_t pc_mocks_get_rotation(void)
{
    return s_cur_rot;
}

void pc_mocks_set_rotation(uint16_t deg)
{
    if (!system_config_is_valid_rotation(deg)) {
        return;
    }
    s_cur_rot = deg;
    (void)system_config_save_rotation(deg);
    (void)pc_display_set_rotation_deg(deg);
    shell_ui_on_rotation_changed();
}

uint16_t pc_mocks_toggle_rotation(void)
{
    if (s_auto_rot) {
        s_auto_rot = false;
        (void)system_config_save_auto_rotation(false);
    }
    uint16_t next = (uint16_t)((s_cur_rot + 90U) % 360U);
    pc_mocks_set_rotation(next);
    return s_cur_rot;
}

bool pc_mocks_has_rotation_sensor(void)
{
    return s_has_rot_sensor;
}

void pc_mocks_set_has_rotation_sensor(bool has_sensor)
{
    s_has_rot_sensor = has_sensor;
    if (!has_sensor) {
        s_auto_rot = false;
    }
}

bool pc_mocks_get_auto_rotation(void)
{
    return (s_has_rot_sensor && s_auto_rot);
}

void pc_mocks_set_auto_rotation(bool enabled)
{
    if (!s_has_rot_sensor) {
        s_auto_rot = false;
        return;
    }
    s_auto_rot = enabled;
    (void)system_config_save_auto_rotation(enabled);
}

uint8_t pc_mocks_get_brightness(void)
{
    return s_brightness;
}

void pc_mocks_set_brightness(uint8_t brightness, bool persist)
{
    s_brightness = system_config_clamp_brightness(brightness);
    if (persist) {
        (void)system_config_save_brightness(s_brightness);
    }
}

void pc_mocks_set_battery_charging(bool charging)
{
    s_battery_charging = charging;
}

bool pc_mocks_get_battery_charging(void)
{
    return s_battery_charging;
}

void pc_mocks_trigger_example(void)
{
    s_trigger_pending = true;
    app_manager_poll_triggers();
}
