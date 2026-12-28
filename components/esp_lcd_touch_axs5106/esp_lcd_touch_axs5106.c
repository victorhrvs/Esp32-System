#include "esp_lcd_touch_axs5106.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"

static const char *TAG = "esp_lcd_touch_axs5106";

#define TOUCH_AXS5106_TOUCH_POINTS_REG (0x01)
#define TOUCH_AXS5106_READ_LEN         (14)
#define TOUCH_AXS5106_I2C_TIMEOUT_MS   (100)

static i2c_master_dev_handle_t s_dev_handle = NULL;
static uint8_t s_last_points = 0;
static uint16_t s_last_x[2] = {0, 0};
static uint16_t s_last_y[2] = {0, 0};
static int64_t s_last_read_us = 0;

static esp_err_t esp_lcd_touch_axs5106_read_data(esp_lcd_touch_handle_t tp);
static bool esp_lcd_touch_axs5106_get_xy(esp_lcd_touch_handle_t tp,
                                         uint16_t *x,
                                         uint16_t *y,
                                         uint16_t *strength,
                                         uint8_t *point_num,
                                         uint8_t max_point_num);
static esp_err_t esp_lcd_touch_axs5106_del(esp_lcd_touch_handle_t tp);
static esp_err_t touch_axs5106_i2c_read(uint8_t reg, uint8_t *data, size_t len);
static esp_err_t touch_axs5106_reset(esp_lcd_touch_handle_t tp);

esp_err_t esp_lcd_touch_new_i2c_axs5106(i2c_master_dev_handle_t dev_handle,
                                        const esp_lcd_touch_config_t *config,
                                        esp_lcd_touch_handle_t *out_touch)
{
    esp_err_t ret = ESP_OK;
    ESP_RETURN_ON_FALSE(dev_handle != NULL && config != NULL && out_touch != NULL,
                        ESP_ERR_INVALID_ARG, TAG, "invalid argument");

    s_dev_handle = dev_handle;

    esp_lcd_touch_handle_t tp = heap_caps_calloc(1, sizeof(esp_lcd_touch_t), MALLOC_CAP_DEFAULT);
    ESP_RETURN_ON_FALSE(tp != NULL, ESP_ERR_NO_MEM, TAG, "no mem for AXS5106 controller");

    tp->read_data = esp_lcd_touch_axs5106_read_data;
    tp->get_xy = esp_lcd_touch_axs5106_get_xy;
    tp->del = esp_lcd_touch_axs5106_del;
    tp->data.lock.owner = portMUX_FREE_VAL;
    memcpy(&tp->config, config, sizeof(esp_lcd_touch_config_t));

    if (tp->config.int_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t int_gpio_config = {
            .mode = GPIO_MODE_INPUT,
            .intr_type = (tp->config.levels.interrupt ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE),
            .pin_bit_mask = BIT64(tp->config.int_gpio_num),
        };
        ret = gpio_config(&int_gpio_config);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "INT GPIO config failed");

        if (tp->config.interrupt_callback) {
            esp_lcd_touch_register_interrupt_callback(tp, tp->config.interrupt_callback);
        }
    }

    if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t rst_gpio_config = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = BIT64(tp->config.rst_gpio_num),
        };
        ret = gpio_config(&rst_gpio_config);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "RST GPIO config failed");
    }

    ret = touch_axs5106_reset(tp);
    ESP_GOTO_ON_ERROR(ret, err, TAG, "AXS5106 reset failed");

    *out_touch = tp;
    return ESP_OK;

err:
    ESP_LOGE(TAG, "Error (0x%x): AXS5106 init failed", ret);
    esp_lcd_touch_axs5106_del(tp);
    *out_touch = NULL;
    return ret;
}

static esp_err_t esp_lcd_touch_axs5106_read_data(esp_lcd_touch_handle_t tp)
{
    ESP_RETURN_ON_FALSE(tp != NULL, ESP_ERR_INVALID_ARG, TAG, "tp is NULL");

    static esp_err_t s_last_i2c_err = ESP_OK;
    uint8_t data[TOUCH_AXS5106_READ_LEN] = {0};
    esp_err_t err = touch_axs5106_i2c_read(TOUCH_AXS5106_TOUCH_POINTS_REG, data, sizeof(data));
    if (err != ESP_OK) {
        if (err != s_last_i2c_err) {
            ESP_LOGW(TAG, "AXS5106 I2C read error: %s", esp_err_to_name(err));
            s_last_i2c_err = err;
        }
        portENTER_CRITICAL(&tp->data.lock);
        tp->data.points = 0;
        s_last_points = 0;
        portEXIT_CRITICAL(&tp->data.lock);
        return err;
    }
    s_last_i2c_err = ESP_OK;

    uint8_t points = data[1] & 0x0F;
    if (points == 0) {
        portENTER_CRITICAL(&tp->data.lock);
        tp->data.points = 0;
        s_last_points = 0;
        s_last_read_us = esp_timer_get_time();
        portEXIT_CRITICAL(&tp->data.lock);
        return ESP_OK;
    }

    if (points > 2) {
        points = 2;
    }

    portENTER_CRITICAL(&tp->data.lock);
    tp->data.points = points;
    s_last_points = points;
    s_last_read_us = esp_timer_get_time();
    for (size_t i = 0; i < points; i++) {
        uint16_t rx = (uint16_t)(((uint16_t)(data[2 + i * 6] & 0x0F) << 8) | data[3 + i * 6]);
        uint16_t ry = (uint16_t)(((uint16_t)(data[4 + i * 6] & 0x0F) << 8) | data[5 + i * 6]);
        tp->data.coords[i].x = rx;
        tp->data.coords[i].y = ry;
        tp->data.coords[i].strength = 0;
        s_last_x[i] = rx;
        s_last_y[i] = ry;
    }
    portEXIT_CRITICAL(&tp->data.lock);

    return ESP_OK;
}

uint8_t esp_lcd_touch_axs5106_get_last_points(esp_lcd_touch_handle_t tp,
                                              uint16_t out_x[2],
                                              uint16_t out_y[2])
{
    if (tp == NULL || out_x == NULL || out_y == NULL) {
        return 0;
    }

    uint8_t count = 0;
    uint16_t rx[2] = {0, 0};
    uint16_t ry[2] = {0, 0};

    portENTER_CRITICAL(&tp->data.lock);
    count = s_last_points;
    if (count > 2) {
        count = 2;
    }
    for (uint8_t i = 0; i < count; i++) {
        rx[i] = s_last_x[i];
        ry[i] = s_last_y[i];
    }
    portEXIT_CRITICAL(&tp->data.lock);

    for (uint8_t i = 0; i < count; i++) {
        uint16_t x = rx[i];
        uint16_t y = ry[i];
        if (tp->config.flags.mirror_x && tp->set_mirror_x == NULL) {
            x = (tp->config.x_max > x) ? (uint16_t)(tp->config.x_max - x) : 0;
        }
        if (tp->config.flags.mirror_y && tp->set_mirror_y == NULL) {
            y = (tp->config.y_max > y) ? (uint16_t)(tp->config.y_max - y) : 0;
        }
        if (tp->config.flags.swap_xy && tp->set_swap_xy == NULL) {
            uint16_t tmp = x;
            x = y;
            y = tmp;
        }
        out_x[i] = x;
        out_y[i] = y;
    }

    return count;
}

uint8_t esp_lcd_touch_axs5106_poll_points(esp_lcd_touch_handle_t tp,
                                          uint16_t out_x[2],
                                          uint16_t out_y[2],
                                          uint32_t max_age_us)
{
    if (tp == NULL || out_x == NULL || out_y == NULL) {
        return 0;
    }

    uint8_t active_points = 0;
    int64_t last_us = 0;
    portENTER_CRITICAL(&tp->data.lock);
    active_points = s_last_points;
    last_us = s_last_read_us;
    portEXIT_CRITICAL(&tp->data.lock);

    if (active_points > 0 && (esp_timer_get_time() - last_us) >= (int64_t)max_age_us) {
        (void)esp_lcd_touch_axs5106_read_data(tp);
    }

    return esp_lcd_touch_axs5106_get_last_points(tp, out_x, out_y);
}

static bool esp_lcd_touch_axs5106_get_xy(esp_lcd_touch_handle_t tp,
                                         uint16_t *x,
                                         uint16_t *y,
                                         uint16_t *strength,
                                         uint8_t *point_num,
                                         uint8_t max_point_num)
{
    if (tp == NULL || x == NULL || y == NULL || point_num == NULL || max_point_num == 0) {
        return false;
    }

    portENTER_CRITICAL(&tp->data.lock);
    *point_num = (tp->data.points > max_point_num ? max_point_num : tp->data.points);
    for (size_t i = 0; i < *point_num; i++) {
        x[i] = tp->data.coords[i].x;
        y[i] = tp->data.coords[i].y;
        if (strength != NULL) {
            strength[i] = tp->data.coords[i].strength;
        }
    }
    tp->data.points = 0;
    portEXIT_CRITICAL(&tp->data.lock);

    return (*point_num > 0);
}

static esp_err_t esp_lcd_touch_axs5106_del(esp_lcd_touch_handle_t tp)
{
    if (tp == NULL) {
        return ESP_OK;
    }

    if (tp->config.int_gpio_num != GPIO_NUM_NC) {
        if (tp->config.interrupt_callback) {
            gpio_isr_handler_remove(tp->config.int_gpio_num);
        }
        gpio_reset_pin(tp->config.int_gpio_num);
    }

    if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
        gpio_reset_pin(tp->config.rst_gpio_num);
    }

    free(tp);
    return ESP_OK;
}

static esp_err_t touch_axs5106_i2c_read(uint8_t reg, uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(s_dev_handle != NULL && data != NULL && len > 0,
                        ESP_ERR_INVALID_ARG, TAG, "invalid i2c read arg");
    esp_err_t ret = i2c_master_transmit(s_dev_handle, &reg, 1, TOUCH_AXS5106_I2C_TIMEOUT_MS);
    if (ret != ESP_OK) {
        return ret;
    }
    return i2c_master_receive(s_dev_handle, data, len, TOUCH_AXS5106_I2C_TIMEOUT_MS);
}

static esp_err_t touch_axs5106_reset(esp_lcd_touch_handle_t tp)
{
    if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
        ESP_RETURN_ON_ERROR(gpio_set_level(tp->config.rst_gpio_num, tp->config.levels.reset), TAG, "RST assert failed");
        vTaskDelay(pdMS_TO_TICKS(10));
        ESP_RETURN_ON_ERROR(gpio_set_level(tp->config.rst_gpio_num, !tp->config.levels.reset), TAG, "RST release failed");
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ESP_OK;
}
