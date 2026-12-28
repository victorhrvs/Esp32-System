#ifndef BSP_PINS_H
#define BSP_PINS_H

#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_oneshot.h"

/* Display LCD comum as placas Waveshare 1.47" (JD9853 172x320, gap Y=34) */
#define BSP_LCD_SPI_HOST        SPI2_HOST
#define BSP_LCD_PIXEL_CLOCK_HZ  (80 * 1000 * 1000)
#define BSP_LCD_H_RES           (172)
#define BSP_LCD_V_RES           (320)
#define BSP_LCD_GAP_X           (0)
#define BSP_LCD_GAP_Y           (34)

#define BSP_I2C_PORT_NUM        I2C_NUM_0
#define BSP_SDCARD_MOUNT_POINT  "/sdcard"

#define BSP_BATTERY_ADC_ENABLED (1)
#define BSP_BATTERY_ADC_ATTEN   ADC_ATTEN_DB_12
#define BSP_BATTERY_DIVIDER     (3.0f)

#if defined(CONFIG_IDF_TARGET_ESP32C6)
/* Waveshare ESP32-C6-Touch-LCD-1.47 (172x320 JD9853 + AXS5106L + SDSPI compartilhado) */
#define BSP_PIN_LCD_SCL         GPIO_NUM_1
#define BSP_PIN_LCD_MOSI        GPIO_NUM_2
#define BSP_PIN_LCD_MISO        GPIO_NUM_3
#define BSP_PIN_LCD_CS          GPIO_NUM_14
#define BSP_PIN_LCD_DC          GPIO_NUM_15
#define BSP_PIN_LCD_RST         GPIO_NUM_22
#define BSP_PIN_LCD_BL          GPIO_NUM_23

/* Touch capacitivo (AXS5106L - I2C addr 0x63) */
#define BSP_PIN_I2C_SDA         GPIO_NUM_18
#define BSP_PIN_I2C_SCL         GPIO_NUM_19
#define BSP_PIN_TP_RST          GPIO_NUM_20
#define BSP_PIN_TP_INT          GPIO_NUM_21

/* microSD via SDSPI compartilhando SPI2_HOST com o LCD */
#define BSP_SDCARD_USE_SDSPI    (1)
#define BSP_PIN_SD_CS           GPIO_NUM_4

/* Botão físico BOOT (Home -> volta ao Launcher) */
#define BSP_PIN_HOME_BTN        GPIO_NUM_9

/* Leitura de bateria via ADC1 (nao conflita com Wi-Fi) */
#define BSP_BATTERY_ADC_UNIT    ADC_UNIT_1
#define BSP_BATTERY_ADC_CHANNEL ADC_CHANNEL_0   /* GPIO0 */

#else
/* Waveshare ESP32-S3-Touch-LCD-1.47 (172x320 JD9853 + AXS5106L + SDMMC 4-bit) */
#define BSP_PIN_LCD_SCL         GPIO_NUM_38
#define BSP_PIN_LCD_MOSI        GPIO_NUM_39
#define BSP_PIN_LCD_MISO        GPIO_NUM_NC
#define BSP_PIN_LCD_CS          GPIO_NUM_21
#define BSP_PIN_LCD_DC          GPIO_NUM_45
#define BSP_PIN_LCD_RST         GPIO_NUM_40
#define BSP_PIN_LCD_BL          GPIO_NUM_46

/* Touch capacitivo (AXS5106L - I2C addr 0x63) */
#define BSP_PIN_I2C_SCL         GPIO_NUM_41
#define BSP_PIN_I2C_SDA         GPIO_NUM_42
#define BSP_PIN_TP_RST          GPIO_NUM_47
#define BSP_PIN_TP_INT          GPIO_NUM_48

/* microSD dedicado (SDMMC 4-bit - sem contenção com SPI do LCD) */
#define BSP_SDCARD_USE_SDSPI    (0)
#define BSP_PIN_SD_CMD          GPIO_NUM_15
#define BSP_PIN_SD_CLK          GPIO_NUM_16
#define BSP_PIN_SD_D0           GPIO_NUM_17
#define BSP_PIN_SD_D1           GPIO_NUM_18
#define BSP_PIN_SD_D2           GPIO_NUM_13
#define BSP_PIN_SD_D3           GPIO_NUM_14

/* Botão físico BOOT (Home -> volta ao Launcher) */
#define BSP_PIN_HOME_BTN        GPIO_NUM_0

/* Leitura de bateria opcional e tolerante a falhas (ADC2 pode conflitar com Wi-Fi) */
#define BSP_BATTERY_ADC_UNIT    ADC_UNIT_2
#define BSP_BATTERY_ADC_CHANNEL ADC_CHANNEL_1   /* GPIO12 */
#endif

#endif /* BSP_PINS_H */
