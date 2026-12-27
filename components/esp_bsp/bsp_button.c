#include "bsp_button.h"
#include "bsp_pins.h"

#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "bsp_button";

#define DEBOUNCE_MS 40U

static bool s_last_raw_pressed = false;
static bool s_stable_pressed = false;
static uint32_t s_last_change_ms = 0;

void bsp_button_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = BIT64(BSP_PIN_HOME_BTN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
    ESP_LOGI(TAG, "BOOT/Home button initialized on GPIO%d", BSP_PIN_HOME_BTN);
}

void bsp_button_reset_for_test(void)
{
    s_last_raw_pressed = false;
    s_stable_pressed = false;
    s_last_change_ms = 0;
}

bool bsp_button_debounce_step(bool raw_pressed, uint32_t now_ms)
{
    if (raw_pressed != s_last_raw_pressed) {
        s_last_raw_pressed = raw_pressed;
        s_last_change_ms = now_ms;
    }

    if ((uint32_t)(now_ms - s_last_change_ms) >= DEBOUNCE_MS && raw_pressed != s_stable_pressed) {
        s_stable_pressed = raw_pressed;
        if (!s_stable_pressed) {
            return true;
        }
    }
    return false;
}

bool bsp_button_poll_home_short_press(uint32_t now_ms)
{
    return bsp_button_debounce_step(gpio_get_level(BSP_PIN_HOME_BTN) == 0, now_ms);
}
