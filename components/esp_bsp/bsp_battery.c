#include "bsp_battery.h"
#include "bsp_pins.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

static const char *TAG = "bsp_battery";

static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_cali_handle = NULL;
static bool s_calibrated = false;
static bool s_inited = false;

static bool battery_cali_init(void)
{
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cfg = {
        .unit_id = BSP_BATTERY_ADC_UNIT,
        .chan = BSP_BATTERY_ADC_CHANNEL,
        .atten = BSP_BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cfg, &s_cali_handle) == ESP_OK) {
        return true;
    }
#endif
    return false;
}

void bsp_battery_init(void)
{
#if BSP_BATTERY_ADC_ENABLED
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BSP_BATTERY_ADC_UNIT,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Battery ADC unit unavailable (%s); continuing without battery read",
                 esp_err_to_name(err));
        s_adc_handle = NULL;
        return;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = BSP_BATTERY_ADC_ATTEN,
    };
    err = adc_oneshot_config_channel(s_adc_handle, BSP_BATTERY_ADC_CHANNEL, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Battery ADC channel config failed (%s)", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc_handle);
        s_adc_handle = NULL;
        return;
    }

    s_calibrated = battery_cali_init();
    s_inited = true;
    ESP_LOGI(TAG, "Battery ADC initialized (calibrated=%d)", (int)s_calibrated);
#else
    ESP_LOGI(TAG, "Battery ADC disabled in bsp_pins.h");
#endif
}

bool bsp_battery_get_voltage(float *voltage, uint16_t *adc_value)
{
    if (voltage != NULL) {
        *voltage = 0.0f;
    }
    if (adc_value != NULL) {
        *adc_value = 0;
    }

    if (!s_inited || s_adc_handle == NULL) {
        return false;
    }

    int raw = 0;
    esp_err_t err = adc_oneshot_read(s_adc_handle, BSP_BATTERY_ADC_CHANNEL, &raw);
    if (err != ESP_OK) {
        /* Falha esperada quando ADC2 conflita com Wi-Fi: sem panic */
        return false;
    }

    if (adc_value != NULL) {
        *adc_value = (uint16_t)raw;
    }

    if (voltage != NULL) {
        if (s_calibrated && s_cali_handle != NULL) {
            int mv = 0;
            if (adc_cali_raw_to_voltage(s_cali_handle, raw, &mv) == ESP_OK) {
                *voltage = ((float)mv / 1000.0f) * BSP_BATTERY_DIVIDER;
                return true;
            }
        }
        *voltage = ((float)raw / 4095.0f) * 3.3f * BSP_BATTERY_DIVIDER;
    }

    return true;
}
