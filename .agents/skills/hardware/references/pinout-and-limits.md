# Pinagem, Limites Elétricos/Térmicos e Comparativo de Placas

Referência técnica extraída de [bsp_pins.h](../../../../components/esp_bsp/bsp_pins.h), [bsp_display.c](../../../../components/esp_bsp/bsp_display.c), [bsp_touch.c](../../../../components/esp_bsp/bsp_touch.c), [bsp_sdcard.c](../../../../components/esp_bsp/bsp_sdcard.c), [bsp_battery.c](../../../../components/esp_bsp/bsp_battery.c), [partitions.csv](../../../../partitions.csv), [sdkconfig.defaults](../../../../sdkconfig.defaults) e [sdkconfig.supermini](../../../../sdkconfig.supermini).

---

## 1. Pinagem da Waveshare ESP32-S3-Touch-LCD-1.47

| Subsistema | Sinal | GPIO / Recurso | Configuração |
| :--- | :--- | :--- | :--- |
| **LCD JD9853** | `SCL` | `GPIO38` | `SPI2_HOST`, `80 MHz`, 4-wire SPI |
| **LCD JD9853** | `MOSI` | `GPIO39` | `MISO` não conectado (`GPIO_NUM_NC`) |
| **LCD JD9853** | `CS` | `GPIO21` | `172×320`, gap `X=0`, `Y=34` |
| **LCD JD9853** | `DC` | `GPIO45` | RGB565_SWAPPED, `invert_color=true` |
| **LCD JD9853** | `RST` | `GPIO40` | Reset hardware do painel |
| **LCD Backlight** | `BL` | `GPIO46` | LEDC `5 kHz`, resolução `10-bit` (0–1023) |
| **Touch AXS5106L** | `SCL` | `GPIO41` | `I2C_NUM_0`, `400 kHz`, pull-up interno |
| **Touch AXS5106L** | `SDA` | `GPIO42` | Endereço 7-bit `0x63`, `glitch_ignore_cnt=7` |
| **Touch AXS5106L** | `RST` | `GPIO47` | Reset hardware do touch |
| **Touch AXS5106L** | `INT` | `GPIO48` | Interrupção de toque |
| **microSD** | `CMD` | `GPIO15` | `SDMMC` 4-bit, `HIGH_SPEED` |
| **microSD** | `CLK` | `GPIO16` | Pull-ups internos (`SDMMC_SLOT_FLAG_INTERNAL_PULLUP`) |
| **microSD** | `D0` | `GPIO17` | Ponto de montagem `/sdcard` |
| **microSD** | `D1` | `GPIO18` | `max_files=6`, `allocation_unit_size=16 KB` |
| **microSD** | `D2` | `GPIO13` | — |
| **microSD** | `D3` | `GPIO14` | — |
| **Botão BOOT/Home** | `BOOT` | `GPIO0` | Ativo em nível baixo, pull-up interno, debounce `40 ms` |
| **Bateria (ADC)** | `VBAT` | `GPIO12` | `ADC_UNIT_2` / `ADC_CHANNEL_1`, `12 dB`, divisor `3.0x` |

---

## 2. Pinagem da Waveshare ESP32-C6-Touch-LCD-1.47

| Subsistema | Sinal | GPIO / Recurso | Configuração |
| :--- | :--- | :--- | :--- |
| **LCD JD9853** | `SCL` | `GPIO1` | `SPI2_HOST`, `80 MHz`, compartilhado com microSD |
| **LCD JD9853** | `MOSI` | `GPIO2` | — |
| **LCD / SD** | `MISO` | `GPIO3` | Necessário para SDSPI do microSD |
| **LCD JD9853** | `CS` | `GPIO14` | `172×320`, gap `X=0`, `Y=34` |
| **LCD JD9853** | `DC` | `GPIO15` | RGB565_SWAPPED, `invert_color=true` |
| **LCD JD9853** | `RST` | `GPIO22` | Reset hardware do painel |
| **LCD Backlight** | `BL` | `GPIO23` | LEDC `5 kHz`, resolução `10-bit` (0–1023) |
| **Touch AXS5106L** | `SDA` | `GPIO18` | `I2C_NUM_0`, `400 kHz`, pull-up interno |
| **Touch AXS5106L** | `SCL` | `GPIO19` | Endereço 7-bit `0x63`, `glitch_ignore_cnt=7`, sem *Repeated Start* (STOP obrigatório); *single-touch* confirmado no C6 |
| **Touch AXS5106L** | `RST` | `GPIO20` | Reset hardware do touch |
| **Touch AXS5106L** | `INT` | `GPIO21` | Interrupção de toque |
| **microSD (SDSPI)** | `CS` | `GPIO4` | Compartilha `SPI2_HOST` (`GPIO1/2/3`), `/sdcard` |
| **Botão BOOT/Home** | `BOOT` | `GPIO9` | Ativo em nível baixo, pull-up interno, debounce `40 ms` |
| **Bateria (ADC)** | `VBAT` | `GPIO0` | **`ADC_UNIT_1` / `ADC_CHANNEL_0`**, `12 dB`, divisor `3.0x` (sem conflito Wi-Fi) |

> [!NOTE]
> A placa física Waveshare ESP32-C6-Touch-LCD-1.47 também possui IMU **QMI8658** no barramento `I2C_NUM_0` (`0x6B`, `WHO_AM_I = 0x05`) usado sob demanda para **rotação automática** (`CTRL7 = 0x01` apenas acelerômetro `±4g / 62.5 Hz` quando habilitado e tela acesa; `0x00` *power-down* caso contrário). A placa também permite GPS externo em UART1 (`GPIO16/17`), atualmente não ativado neste firmware unificado.

---

## 3. Cadeia de Energia e Limites — Waveshare + LiPo 802040

### Bateria LiPo 802040 3.7 V 700 mAh (2 fios com PCM)
| Parâmetro | Valor / Limite | Observação |
| :--- | :--- | :--- |
| Dimensões / Energia | `8 × 20 × 40 mm` / `2.59 Wh` | Verificar folga mecânica sem compressão na célula |
| Fiação / Termistor | 2 fios (`+` / `-`), **sem NTC** | Sem proteção térmica automática durante carga |
| Tensão nominal / máxima | `3.7 V` / `4.20 V ± 0.05 V` | Carregamento CC/CV |
| Corte recomendado (SW) | `3.30–3.40 V` (OTA: `>= 3.50 V`) | Corte físico típico da célula: `3.0 V` (PCM: `~2.3–2.5 V`) |
| Corrente de carga | `140–350 mA` (0.2C–0.5C), máx. `700 mA` (1C) | Validar resistor `ISET` do ETA6098 na revisão da placa |
| Corrente de descarga | Padrão `140 mA`, máx. contínua `700 mA` (1C) | Não projetada para altas taxas de descarga |
| Temp. de carga | `0 °C` a `45 °C` | **Crítico em carro ao sol** (cabine pode passar de 65 °C) |
| Temp. de descarga | `-20 °C` a `60 °C` | Acima de 45–60 °C reduz vida útil rapidamente |
| Armazenamento | `-10 °C` a `35 °C`, **40%–60% (~3.8 V)** | Recarregar a cada 3–6 meses se inativa |

### CIs de Energia da Waveshare 1.47"
| CI | Especificação | Ponto de Atenção |
| :--- | :--- | :--- |
| **ETA6098** | Carregador *switch-mode* 1S Li-ion/LiPo com *power path* (eficiência até ~95%, `Iq` ~1 µA em bateria) | Conferir polaridade no **MX1.25** e corrente definida pelo resistor `ISET` da revisão física da PCB |
| **ME6217C33M5G** | LDO CMOS `3.3 V ±1%`, máx. **`800 mA`**, Vin `2.0–6.5 V`, proteção térmica ~160 °C | Evitar somar picos de Wi-Fi TX + BLE + LCD 100% + escrita SD |

---

## 4. Comparativo: Waveshare S3 vs. Waveshare C6 vs. ESP32-S3 SuperMini

| Item | Waveshare ESP32-S3-Touch-LCD-1.47 | Waveshare ESP32-C6-Touch-LCD-1.47 | ESP32-S3 SuperMini (`FH4R2`) |
| :--- | :--- | :--- | :--- |
| **SoC** | `ESP32-S3R8` (240 MHz dual-core Xtensa) | `ESP32-C6FH8` (160 MHz single-core RISC-V) | `ESP32-S3FH4R2` (240 MHz dual-core Xtensa) |
| **Chip ID (OTA)** | `0x0009` | `0x000D` | `0x0009` |
| **Flash** | `16 MB` **QIO** @ 80 MHz | `8 MB` **DIO** @ 80 MHz | `4 MB` **DIO** @ 80 MHz |
| **PSRAM** | `8 MB` **Octal (OPI)** @ 80 MHz | **Nenhuma** (~512 KB SRAM interna) | `2 MB` **Quad** @ 80 MHz |
| **Perfil / Build** | `sdkconfig.defaults` → `build/` | `sdkconfig.esp32c6` → `build_c6/` | `sdkconfig.supermini` → `build_supermini/` |
| **Partições** | `partitions.csv` (`ota_0` 4M + `ota_1` 4M + `coredump`) | `partitions_esp32c6.csv` (`ota_0` 3584K + `ota_1` 3584K + `coredump`) | `partitions_supermini_ota.csv` (`ota_0` 1984K + `ota_1` 1984K) |
| **Modo bancada** | `CONFIG_SYSTEM_HEADLESS_BENCH=n` (**0 B** linkados) | `CONFIG_SYSTEM_HEADLESS_BENCH=n` (**0 B** linkados) | `CONFIG_SYSTEM_HEADLESS_BENCH=y` (`supermini_bench`) |
| **Buffer LVGL DMA** | `320×43` double (~55 KB) | `320×20` double (~25.6 KB) | N/A (headless) |
| **microSD** | **SDMMC 4-bit** dedicado | **SDSPI** compartilhado com LCD (`CS=GPIO4`) | Não (partição FAT 512K em `unity-app`) |
| **Bateria ADC** | `ADC2_CH1` (`GPIO12`, conflita com Wi-Fi) | **`ADC1_CH0` (`GPIO0`, livre de Wi-Fi)** | Não |
| **Botão BOOT/Home** | `GPIO0` | `GPIO9` | `GPIO0` |
| **Rádios** | Wi-Fi + BLE 5.0 | Wi-Fi 6 (2.4 GHz) + BLE 5.0 | Wi-Fi + BLE 5.0 |
| **Console** | USB-Serial/JTAG | USB-Serial/JTAG | USB-Serial/JTAG (cai em `light_sleep`) |
