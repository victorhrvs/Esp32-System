#include "bsp_battery.h"
#include "bsp_pins.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "bsp_battery";

#define BSP_BATTERY_AVG_SAMPLES  8
#define BSP_BATTERY_EMA_ALPHA    0.25f
#define BSP_BATTERY_CACHE_TTL_MS 120000U
#define BSP_BATTERY_EMA_SNAP_V   0.35f

static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_cali_handle = NULL;
static bool s_calibrated = false;
static bool s_inited = false;
static bool s_has_filtered = false;
static float s_filtered_v = 0.0f;
static uint16_t s_last_raw = 0U;
static uint32_t s_last_valid_ms = 0U;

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
    s_has_filtered = false;
    s_filtered_v = 0.0f;
    s_last_raw = 0U;
    s_last_valid_ms = 0U;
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

    int32_t sum = 0;
    int valid_cnt = 0;
    for (int i = 0; i < BSP_BATTERY_AVG_SAMPLES; i++) {
        int sample = 0;
        esp_err_t err = adc_oneshot_read(s_adc_handle, BSP_BATTERY_ADC_CHANNEL, &sample);
        if (err != ESP_OK) {
            if (valid_cnt == 0) {
                /* Falha esperada quando ADC2 conflita com Wi-Fi: sai rapido sem spin */
                break;
            }
            continue;
        }
        sum += sample;
        valid_cnt++;
    }

    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (valid_cnt == 0) {
        if (s_has_filtered && (int32_t)(now_ms - s_last_valid_ms) >= 0 &&
            (uint32_t)(now_ms - s_last_valid_ms) <= BSP_BATTERY_CACHE_TTL_MS) {
            if (adc_value != NULL) {
                *adc_value = s_last_raw;
            }
            if (voltage != NULL) {
                *voltage = s_filtered_v;
            }
            return true;
        }
        return false;
    }

    int raw = (int)(sum / valid_cnt);
    float instant_v = 0.0f;
    bool got_cali = false;
    if (s_calibrated && s_cali_handle != NULL) {
        int mv = 0;
        if (adc_cali_raw_to_voltage(s_cali_handle, raw, &mv) == ESP_OK) {
            instant_v = ((float)mv / 1000.0f) * BSP_BATTERY_DIVIDER;
            got_cali = true;
        }
    }
    if (!got_cali) {
        instant_v = ((float)raw / 4095.0f) * 3.3f * BSP_BATTERY_DIVIDER;
    }

    if (!s_has_filtered ||
        (instant_v - s_filtered_v) > BSP_BATTERY_EMA_SNAP_V ||
        (s_filtered_v - instant_v) > BSP_BATTERY_EMA_SNAP_V) {
        s_filtered_v = instant_v;
        s_has_filtered = true;
    } else {
        s_filtered_v += BSP_BATTERY_EMA_ALPHA * (instant_v - s_filtered_v);
    }
    s_last_raw = (uint16_t)raw;
    s_last_valid_ms = now_ms;

    if (adc_value != NULL) {
        *adc_value = s_last_raw;
    }
    if (voltage != NULL) {
        *voltage = s_filtered_v;
    }

    return true;
}
