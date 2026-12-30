#include <string.h>
#include "unity.h"
#include "system_hal.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "nvs.h"
#endif

static bool mock_provider(system_hal_info_t *out)
{
    snprintf(out->chip_name, sizeof(out->chip_name), "Mock-S3");
    out->cpu_freq_mhz = 240;
    out->has_temp = true;
    out->chip_temp_c = 41.5f;
    out->psram_total_bytes = 8U * 1024U * 1024U;
    out->psram_free_bytes = 7U * 1024U * 1024U;
    return true;
}

TEST_CASE("system_hal rejeita ponteiro NULL", "[system_hal]")
{
    TEST_ASSERT_FALSE(system_hal_get_info(NULL));
}

TEST_CASE("system_hal suporta injecao de provider mock", "[system_hal]")
{
    system_hal_set_provider(mock_provider);
    system_hal_info_t info;
    TEST_ASSERT_TRUE(system_hal_get_info(&info));
    TEST_ASSERT_EQUAL_STRING("Mock-S3", info.chip_name);
    TEST_ASSERT_EQUAL_UINT32(240, info.cpu_freq_mhz);
    TEST_ASSERT_TRUE(info.has_temp);
    system_hal_set_provider(NULL);
}

TEST_CASE("system_hal detecta carregamento hibrido (USB ou VBAT >= 4.22V)", "[system_hal]")
{
    TEST_ASSERT_FALSE(system_hal_eval_battery_charging(4.25f, false, true));
    TEST_ASSERT_FALSE(system_hal_eval_battery_charging(4.15f, true, false));
    TEST_ASSERT_TRUE(system_hal_eval_battery_charging(4.15f, true, true));
    TEST_ASSERT_FALSE(system_hal_eval_battery_charging(4.21f, true, false));
    TEST_ASSERT_TRUE(system_hal_eval_battery_charging(4.22f, true, false));
}

TEST_CASE("system_hal mapeia esp_reset_reason para strings legiveis", "[system_hal]")
{
    TEST_ASSERT_EQUAL_STRING("POWERON", system_hal_reset_reason_to_str(1));
    TEST_ASSERT_EQUAL_STRING("PANIC", system_hal_reset_reason_to_str(4));
    TEST_ASSERT_EQUAL_STRING("TASK_WDT", system_hal_reset_reason_to_str(6));
    TEST_ASSERT_EQUAL_STRING("BROWNOUT", system_hal_reset_reason_to_str(9));
    TEST_ASSERT_EQUAL_STRING("DEEPSLEEP", system_hal_reset_reason_to_str(8));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", system_hal_reset_reason_to_str(0));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", system_hal_reset_reason_to_str(99));
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
TEST_CASE("system_hal hardware real (sem mock) e margem de stack", "[system_hal][hw]")
{
    system_hal_set_provider(NULL);
    system_hal_init();

    system_hal_info_t info;
    TEST_ASSERT_TRUE(system_hal_get_info(&info));
    TEST_ASSERT_NOT_NULL(strstr(info.chip_name, "ESP32-S3"));
    TEST_ASSERT_EQUAL_UINT32(240U, info.cpu_freq_mhz);
    TEST_ASSERT_TRUE(info.has_temp);
    TEST_ASSERT_TRUE(info.chip_temp_c > 0.0f && info.chip_temp_c < 90.0f);
    TEST_ASSERT_GREATER_THAN_UINT32(0U, info.ram_total_bytes);
    TEST_ASSERT_GREATER_THAN_UINT32(0U, info.ram_free_bytes);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(info.ram_total_bytes, info.ram_free_bytes);
    TEST_ASSERT_GREATER_THAN_UINT32(0U, info.flash_total_bytes);
    TEST_ASSERT_FALSE(info.sd_mounted);

    uint32_t stack_free_bytes = (uint32_t)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t));
    printf("[system_hal] temp=%.1fC cpu=%uMHz ram_free=%u/%u flash=%u stack_free=%uB\n",
           (double)info.chip_temp_c,
           (unsigned)info.cpu_freq_mhz,
           (unsigned)info.ram_free_bytes,
           (unsigned)info.ram_total_bytes,
           (unsigned)info.flash_total_bytes,
           (unsigned)stack_free_bytes);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1024U, stack_free_bytes);

    system_hal_deinit();
}

static RTC_DATA_ATTR uint32_t s_rtc_canary = 0U;

TEST_CASE("sleep wakeup ext0 GPIO0, pre-flight light sleep e retencao RTC/NVS", "[system_hal][sleep][hw]")
{
    /* Valida API de wakeup por GPIO0 (ext0) sem entrar em Deep Sleep */
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0));
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL));

    /* Valida pre-flight real do ESP-IDF (5ms < overhead 8.6ms) sem desligar o PHY USB-Serial/JTAG */
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_enable_timer_wakeup(5000ULL));
    TEST_ASSERT_EQUAL(ESP_ERR_SLEEP_TOO_SHORT_SLEEP_DURATION, esp_light_sleep_start());
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL));

    /* Valida configuracao de timer >= overhead e desativacao limpa */
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_enable_timer_wakeup(25000ULL));
    TEST_ASSERT_EQUAL(ESP_OK, esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL));

    /* Valida integridade de sentinela RTC_DATA_ATTR e NVS */
    s_rtc_canary = 0xA55A1234U;
    nvs_handle_t nvs = 0;
    TEST_ASSERT_EQUAL(ESP_OK, nvs_open("sleep_tst", NVS_READWRITE, &nvs));
    TEST_ASSERT_EQUAL(ESP_OK, nvs_set_u32(nvs, "canary", 0xCAFEBABEU));
    TEST_ASSERT_EQUAL(ESP_OK, nvs_commit(nvs));
    nvs_close(nvs);

    TEST_ASSERT_EQUAL_HEX32(0xA55A1234U, s_rtc_canary);

    uint32_t nvs_val = 0;
    TEST_ASSERT_EQUAL(ESP_OK, nvs_open("sleep_tst", NVS_READWRITE, &nvs));
    TEST_ASSERT_EQUAL(ESP_OK, nvs_get_u32(nvs, "canary", &nvs_val));
    TEST_ASSERT_EQUAL_HEX32(0xCAFEBABEU, nvs_val);
    (void)nvs_erase_key(nvs, "canary");
    (void)nvs_commit(nvs);
    nvs_close(nvs);
}
#endif
