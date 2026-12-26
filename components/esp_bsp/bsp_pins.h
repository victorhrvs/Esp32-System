#ifndef BSP_PINS_H
#define BSP_PINS_H

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_oneshot.h"

/* Waveshare ESP32-S3-Touch-LCD-1.47 (172x320 JD9853 + AXS5106L + SDMMC 4-bit) */

/* Display LCD (JD9853 - 4-wire SPI) */
#define BSP_LCD_SPI_HOST        SPI2_HOST
#define BSP_LCD_PIXEL_CLOCK_HZ  (80 * 1000 * 1000)
#define BSP_LCD_H_RES           (172)
#define BSP_LCD_V_RES           (320)
#define BSP_LCD_GAP_X           (0)
#define BSP_LCD_GAP_Y           (34)

#define BSP_PIN_LCD_SCL         GPIO_NUM_38
#define BSP_PIN_LCD_MOSI        GPIO_NUM_39
#define BSP_PIN_LCD_MISO        GPIO_NUM_NC
#define BSP_PIN_LCD_CS          GPIO_NUM_21
#define BSP_PIN_LCD_DC          GPIO_NUM_45
#define BSP_PIN_LCD_RST         GPIO_NUM_40
#define BSP_PIN_LCD_BL          GPIO_NUM_46

/* Touch capacitivo (AXS5106L - I2C addr 0x63) */
#define BSP_I2C_PORT_NUM        I2C_NUM_0
#define BSP_PIN_I2C_SCL         GPIO_NUM_41
#define BSP_PIN_I2C_SDA         GPIO_NUM_42
#define BSP_PIN_TP_RST          GPIO_NUM_47
#define BSP_PIN_TP_INT          GPIO_NUM_48

/* microSD dedicado (SDMMC 4-bit - sem contenção com SPI do LCD) */
#define BSP_SDCARD_MOUNT_POINT  "/sdcard"
#define BSP_PIN_SD_CMD          GPIO_NUM_15
#define BSP_PIN_SD_CLK          GPIO_NUM_16
#define BSP_PIN_SD_D0           GPIO_NUM_17
#define BSP_PIN_SD_D1           GPIO_NUM_18
#define BSP_PIN_SD_D2           GPIO_NUM_13
#define BSP_PIN_SD_D3           GPIO_NUM_14

/* Botão físico BOOT (Home -> volta ao Launcher) */
#define BSP_PIN_HOME_BTN        GPIO_NUM_0

/* Leitura de bateria opcional e tolerante a falhas (ADC2 pode conflitar com Wi-Fi) */
#define BSP_BATTERY_ADC_ENABLED (1)
#define BSP_BATTERY_ADC_UNIT    ADC_UNIT_2
#define BSP_BATTERY_ADC_CHANNEL ADC_CHANNEL_1   /* GPIO12 */
#define BSP_BATTERY_ADC_ATTEN   ADC_ATTEN_DB_12
#define BSP_BATTERY_DIVIDER     (3.0f)

#endif /* BSP_PINS_H */
