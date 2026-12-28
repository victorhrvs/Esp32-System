#include "bsp_qmi8658.h"

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "bsp_qmi8658";

#define QMI8658_REG_WHO_AM_I     (0x00)
#define QMI8658_REG_CTRL1        (0x02)
#define QMI8658_REG_CTRL2        (0x03)
#define QMI8658_REG_CTRL7        (0x08)
#define QMI8658_REG_STATUS0      (0x2E)
#define QMI8658_REG_AX_L         (0x35)
#define QMI8658_REG_RESET        (0x60)

#define QMI8658_WHO_AM_I_VAL     (0x05)
#define QMI8658_RESET_CMD        (0xB0)
#define QMI8658_ACC_SCALE_4G     (4.0f / 32768.0f)
#define QMI8658_I2C_TIMEOUT_MS   (50)

static i2c_master_dev_handle_t s_dev_handle = NULL;
static bool s_present = false;
static bool s_enabled = false;

static esp_err_t qmi_read_reg(uint8_t reg, uint8_t *data, size_t len)
{
    if (s_dev_handle == NULL || data == NULL || len == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_transmit_receive(s_dev_handle, &reg, 1, data, len, QMI8658_I2C_TIMEOUT_MS);
}

static esp_err_t qmi_write_reg(uint8_t reg, uint8_t value)
{
    if (s_dev_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(s_dev_handle, buf, sizeof(buf), QMI8658_I2C_TIMEOUT_MS);
}

bool bsp_qmi8658_init(i2c_master_bus_handle_t bus_handle)
{
    if (bus_handle == NULL) {
        s_present = false;
        return false;
    }
    if (s_dev_handle != NULL) {
        return s_present;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BSP_QMI8658_I2C_ADDR,
        .scl_speed_hz = 400000,
    };

    esp_err_t err = i2c_master_bus_add_device(bus_handle, &dev_cfg, &s_dev_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed adding QMI8658 I2C device: %s", esp_err_to_name(err));
        s_dev_handle = NULL;
        s_present = false;
        return false;
    }

    uint8_t who = 0;
    err = qmi_read_reg(QMI8658_REG_WHO_AM_I, &who, 1);
    if (err != ESP_OK || who != QMI8658_WHO_AM_I_VAL) {
        ESP_LOGI(TAG, "QMI8658 not detected (err=%s, who=0x%02X)", esp_err_to_name(err), (unsigned)who);
        (void)i2c_master_bus_rm_device(s_dev_handle);
        s_dev_handle = NULL;
        s_present = false;
        return false;
    }

    err = qmi_write_reg(QMI8658_REG_RESET, QMI8658_RESET_CMD);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = qmi_write_reg(QMI8658_REG_CTRL1, 0x40); /* auto-increment address */
    }
    if (err == ESP_OK) {
        err = qmi_write_reg(QMI8658_REG_CTRL2, 0x16); /* accel ±4g, 62.5 Hz */
    }
    if (err == ESP_OK) {
        err = qmi_write_reg(QMI8658_REG_CTRL7, 0x00); /* power-down until requested */
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "QMI8658 init config failed: %s", esp_err_to_name(err));
        (void)i2c_master_bus_rm_device(s_dev_handle);
        s_dev_handle = NULL;
        s_present = false;
        return false;
    }

    s_present = true;
    s_enabled = false;
    ESP_LOGI(TAG, "QMI8658 initialized (addr=0x%02X, idle power-down)", (unsigned)BSP_QMI8658_I2C_ADDR);
    return true;
}

bool bsp_qmi8658_is_present(void)
{
    return s_present;
}

void bsp_qmi8658_set_enabled(bool enabled)
{
    if (!s_present || s_dev_handle == NULL || s_enabled == enabled) {
        return;
    }
    esp_err_t err = qmi_write_reg(QMI8658_REG_CTRL7, enabled ? 0x01 : 0x00);
    if (err == ESP_OK) {
        s_enabled = enabled;
        ESP_LOGI(TAG, "QMI8658 accel -> %s", enabled ? "ON" : "POWER_DOWN");
    } else {
        ESP_LOGW(TAG, "QMI8658 CTRL7 write failed: %s", esp_err_to_name(err));
    }
}

bool bsp_qmi8658_read_accel_g(float *ax_g, float *ay_g, float *az_g)
{
    if (!s_present || !s_enabled || ax_g == NULL || ay_g == NULL || az_g == NULL) {
        return false;
    }

    uint8_t status = 0;
    if (qmi_read_reg(QMI8658_REG_STATUS0, &status, 1) != ESP_OK) {
        return false;
    }
    if ((status & 0x01U) == 0U) {
        return false;
    }

    uint8_t raw[6] = {0};
    if (qmi_read_reg(QMI8658_REG_AX_L, raw, sizeof(raw)) != ESP_OK) {
        return false;
    }

    int16_t rx = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
    int16_t ry = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
    int16_t rz = (int16_t)((uint16_t)raw[4] | ((uint16_t)raw[5] << 8));

    float x = (float)rx * QMI8658_ACC_SCALE_4G;
    float y = (float)ry * QMI8658_ACC_SCALE_4G;
    float z = (float)rz * QMI8658_ACC_SCALE_4G;

#if BSP_QMI8658_SWAP_XY
    float tmp = x;
    x = y;
    y = tmp;
#endif
#if BSP_QMI8658_INVERT_X
    x = -x;
#endif
#if BSP_QMI8658_INVERT_Y
    y = -y;
#endif

    *ax_g = x;
    *ay_g = y;
    *az_g = z;
    return true;
}
