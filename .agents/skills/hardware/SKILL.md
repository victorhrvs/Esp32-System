---
name: hardware
description: >-
  Inventario de hardware, especificacoes eletricas/termicas, pinagem e regras de
  operacao e preservacao contra degradacao do sistema ESP32-S3 Touch LCD 1.47 e
  ESP32-C6 Touch LCD 1.47 (Waveshare S3/C6, bateria LiPo 802040 3.7V 700mAh 2 fios,
  SuperMini de bancada, ELM327 BLE, Android AutoMonitor e perifericos HID). Use
  sempre que projetar drivers, gerenciamento de energia/bateria, gravacao em
  Flash/NVS/microSD, uso de radios/display ou avaliar limites fisicos e termicos.
---

# Hardware, Limites Físicos e Preservação contra Degradação

Esta skill documenta todo o hardware utilizado no projeto **ESP32-S3-Touch-LCD-1.47**, suas restrições elétricas/térmicas e as práticas obrigatórias de hardware e software para garantir funcionamento estável e reduzir a degradação dos componentes — especialmente em ambiente automotivo (**Honda Civic LX 2005**).

Para o mapa completo de GPIOs, limites elétricos/térmicos detalhados e a tabela comparativa **Waveshare vs. SuperMini**, consulte [Pinagem, Limites e Comparativo](./references/pinout-and-limits.md).

---

## 1. Inventário de Hardware do Projeto

| Componente | Modelo / Especificação Principal | Função no Projeto |
| :--- | :--- | :--- |
| **Placa principal** | **Waveshare ESP32-S3-Touch-LCD-1.47** (`ESP32-S3R8`, dual-core Xtensa LX7 @ 240 MHz, 16 MB Flash QIO, 8 MB PSRAM OPI) | Unidade final de produção (Launcher, apps e uso automotivo) |
| **Placa secundária** | **Waveshare ESP32-C6-Touch-LCD-1.47** (`ESP32-C6FH8`, single-core RISC-V @ 160 MHz, 8 MB Flash DIO, **sem PSRAM**, IMU **QMI8658**) | Suporte multi-target isolado (`build_c6/`, `sdkconfig.esp32c6`, SDSPI compartilhado, bateria `ADC1`, auto-rotação sob demanda) |
| **Display LCD** | **1.47" IPS JD9853** (`172×320`, gap físico `Y=34`, SPI 4 fios @ `80 MHz`, RGB565_SWAPPED, backlight PWM `5 kHz`) | Interface gráfica LVGL 9.6 (paisagem `320×172` e retrato `172×320`) |
| **Touch capacitivo** | **AXS5106L** (I2C0 `400 kHz`, endereço `0x63`, sem *Repeated Start*, *single-touch* no firmware físico C6) | Navegação por toque, gestos e `app_trackpad` (com **Edge Scroll** 1 dedo) |
| **Armazenamento** | **microSD** em barramento dedicado **SDMMC 4-bit** (`HIGH_SPEED`, `/sdcard`, pull-ups internos) | Logs CSV contínuos do `app_obd2` e gestão automática de espaço |
| **Gerenciador de carga** | **ETA6098** (*switch-mode* Li-ion/LiPo 1 célula + *power path*, conector **MX1.25 2 pinos**) | Carga da bateria via USB-C e alimentação simultânea do sistema |
| **Regulador 3.3 V** | **ME6217C33M5G** (LDO CMOS `3.3 V`, máx. `800 mA`, *dropout* ~100 mV @ 300 mA, SOT-23-5) | Rail principal de 3.3 V para ESP32-S3, LCD, touch e microSD |
| **Medição de bateria** | Divisor resistivo `3.0x` em **`GPIO12` (`ADC2_CH1`, atenuação `12 dB`)** com *curve fitting* | Telemetria no `System Info` e trava de segurança do OTA (`>= 3.50 V`) |
| **Bateria** | **LiPo 802040 3.7 V 700 mAh (2 fios com PCM)** — `8 × 20 × 40 mm` (`2.59 Wh`) | Alimentação portátil/backup sem depender apenas do USB-C |
| **Placa de bancada** | **ESP32-S3 SuperMini (`ESP32-S3FH4R2`)** — 4 MB Flash DIO, 2 MB PSRAM Quad, USB-Serial/JTAG, `GPIO0` | Testes unitários (`unity-app`), OTA A/B (`build_supermini`) e ponte BLE Android (`supermini_bench`) |
| **Ecossistema externo** | **ELM327 BLE**, Smartphone **Android (AutoMonitor, GATT `0xFF50..0xFF54`)**, periféricos **BLE HID (HOGP)** | Telemetria OBD2, sync de hora/GPS, wake `CAR_ON`, teclado/mouse/gamepad e modo Trackpad |

> [!NOTE]
> A bateria **LiPo 802040** (`MLBU1429068751`) possui **2 fios (sem termistor NTC)** e placa de proteção **PCM** integrada contra sobrecarga, sobredescarga e curto-circuito. Valores típicos da célula 802040: carga recomendada **0.2C–0.5C (`140–350 mA`)**, carga máxima **1C (`700 mA`)**, descarga contínua máxima **1C (`700 mA`)**, tensão nominal **3.7 V** (faixa útil `3.0–4.20 V`).

---

## 2. Cuidados Críticos com a Bateria LiPo 802040 (Segurança e Degradação)

1. **Verifique a polaridade no conector MX1.25 ANTES de plugar**
   - **Nunca** confie apenas nas cores dos fios (vermelho/preto): baterias de reposição frequentemente vêm com pinagem invertida em relação ao conector MX1.25 da Waveshare.
   - Meça com multímetro e confira a serigrafia `+` / `-` (`VBAT` / `GND`) na placa antes da primeira conexão. Inversão pode danificar imediatamente o **ETA6098** e/ou a trilha de alimentação.

2. **Confirme a corrente de carga programada no ETA6098**
   - O **ETA6098** suporta até 2.5 A dependendo do resistor `ISET` (na placa Waveshare, tipicamente escalonado para carga segura em torno de `<= 500 mA`).
   - Para a **802040 de 700 mAh**, o ideal é **`<= 350 mA` (0.5C)** — e **nunca acima de `700 mA` (1C)** — para evitar aquecimento e perda prematura de capacidade.

3. **Calor automotivo + ausência de termistor NTC (risco crítico!)**
   - Como a célula é **2 fios (sem NTC)**, o **ETA6098** não consegue detectar superaquecimento da bateria para interromper a carga.
   - Limites típicos da química LiPo 802040:
     - **Carga segura:** `0 °C` a `45 °C` (carregar acima de 45 °C acelera drasticamente a degradação e aumenta risco de inchaço/*thermal runaway*; abaixo de 0 °C causa *lithium plating*).
     - **Descarga segura:** `-20 °C` a `60 °C`.
   - O painel de um carro estacionado ao sol ultrapassa facilmente **`65–75 °C`**.
   - **Regras práticas:**
     - **Não** carregue sob sol direto ou com o interior do carro quente.
     - **Não** deixe a bateria 802040 montada permanentemente em painel fechado exposto ao sol (prefira suporte removível, proteção térmica ou alimentação somente via USB quando o carro ficar no sol).
     - **Inspecione visualmente** periodicamente contra inchaço (*swelling*), odor doce/químico ou aquecimento anormal em carga; descarte imediatamente se houver deformação.

4. **Preservação de ciclos em software**
   - Evite descargas profundas abaixo de **`3.30–3.40 V`** (a célula aceita até 3.0 V e o PCM só corta perto de `2.3–2.5 V` como última defesa — acionar o PCM com frequência degrada severamente a célula).
   - Mantenha a trava de OTA em [ota_service.c](../../../components/services/ota_service/src/ota_service.c) (`>= 3.50 V`).
   - Para armazenamento prolongado (semanas/meses sem uso), mantenha a bateria em **40%–60% (~3.80–3.85 V)** em local fresco e recarregue a cada 3–6 meses.
   - **Conflito hardware `ADC2_CH1` × Wi-Fi (ESP32-S3):** no S3, sempre leia `bsp_battery_get_voltage()` **antes** de ativar o `wifi_service` (ex.: pré-checagem do OTA), pois o Wi-Fi ocupa o `ADC2` ([bsp_battery.c](../../../components/esp_bsp/bsp_battery.c)). No **ESP32-C6**, a bateria usa **`ADC1_CH0` (`GPIO0`)**, sem conflito com Wi-Fi.

---

## 3. Atenção por Subsistema (Funcionamento e Redução de Degradação)

### Energia, LDO ME6217 (`800 mA`) e Coexistência de Rádios
- O LDO **ME6217C33M5G** entrega no máximo **`800 mA`**. Picos simultâneos de **Wi-Fi TX (~300–400 mA)** + **BLE scan** + **LCD 100%** + **escrita microSD** podem causar *brownout* no ESP32-S3, aquecer o LDO (dissipação linear) e exigir mais que **1C (`700 mA`)** da bateria 802040.
- **Regras:** mantenha `ble_service` e `wifi_service` sob demanda (`refcount == 0` fora de uso) e pause o scan BLE durante uploads Wi-Fi / OTA (`ble_service_pause_scan_for_wifi()`).

### Flash NOR (`16 MB` Waveshare / `4 MB` SuperMini) e NVS
- Flash NOR suporta tipicamente ~100.000 ciclos de apagamento por setor.
- **Regras:**
  - **Nunca** grave NVS em timers, loops ou a cada movimento de slider durante o arraste (salve apenas quando o valor final for confirmado/mudar de fato).
  - Evite gravações de *flash*/OTA repetitivas sem necessidade e mantenha `ota_0`/`ota_1` com folga e *rollback* habilitado (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`).

### microSD (SDMMC 4-bit no S3 / SDSPI compartilhado no C6)
- No **ESP32-S3**, o microSD usa barramento dedicado **SDMMC 4-bit** (sem contenção com o LCD).
- No **ESP32-C6** (sem periférico SDMMC), o microSD usa **SDSPI** no mesmo `SPI2_HOST` do LCD (`CS=GPIO4`) — escritas pesadas podem gerar pequenas pausas visuais no refresh da tela; mantenha `storage_service_sdcard_lock()` em todo acesso.
- Cartões microSD comuns degradam rápido com gravação contínua de logs CSV e calor/vibração automotiva.
- **Regras:**
  - Use cartão **High Endurance / Industrial** (suporta melhor ciclos contínuos e temperatura ampliada).
  - Serializar todo acesso entre UI, logger e upload com `storage_service_sdcard_lock()` / `unlock()`.
  - Manter limpeza automática de `.csv.uploaded` e política de espaço livre em [obd_logger.c](../../../apps/app_obd2/src/obd_logger.c) (evitar operar constantemente quase cheio).
  - Nunca remover o cartão ou cortar alimentação durante escrita ou formatação FAT.

### Display IPS JD9853 e Backlight (PWM `5 kHz`)
- Brilho máximo contínuo aumenta o consumo, o aquecimento da traseira da placa (onde a LiPo geralmente fica colada) e o desgaste dos LEDs do backlight.
- **Regras:**
  - Operar preferencialmente entre **50% e 70%** de brilho em uso normal.
  - Desligar o backlight (`duty = 0`, gerenciado por `screen_power`) quando ocioso com o carro desligado (`CAR_STATE_OFF`).
  - Usar `.buff_dma = true` em RAM interna para manter SPI @ `80 MHz` estável e **sempre** rotacionar via `lv_display_set_rotation()`.

### Touch Capacitivo AXS5106L (I2C0 `400 kHz`)
- **Protocolo I2C (crítico):** o AXS5106L **não aceita *Repeated Start*** — use sempre `i2c_master_transmit()` (com STOP) seguido de `i2c_master_receive()` separados (nunca `i2c_master_transmit_receive()`).
- **Single-touch validado na Waveshare C6:** o registrador `0x01` reporta no máximo `0x01` (bytes `8..13` permanecem `0xFF`). Por isso, o `app_trackpad` usa **Edge Scroll com 1 dedo na borda direita** (`28 px` horizontal / `24 px` vertical), mantendo o caminho de 2 dedos caso alguma revisão futura suporte multitouch.
- Manter filtro de ruído (`glitch_ignore_cnt = 7` em [bsp_i2c.c](../../../components/esp_bsp/bsp_i2c.c)) e pull-ups habilitados — crucial em ambiente automotivo com ruído elétrico do alternador/ignição.
- Manter reset por hardware (delay pós-reset `>= 50 ms`) e evitar polling desnecessário com tela desligada.
- Evitar pressão mecânica excessiva ou objetos pontiagudos sobre o vidro capacitivo.

### SoC ESP32-S3, Memória e Sleep
- Monitorar temperatura interna via [system_hal.c](../../../components/drivers/system_hal/src/system_hal.c) (valores normais de bancada: `~40–50 °C`; investigar ventilação/carga/consumo se passar de `75 °C`).
- Preservar RAM interna (buffers DMA e pilha NimBLE ficam em RAM interna; alocações `>= 16 KB` e Wi-Fi/LwIP preferem PSRAM em [sdkconfig.defaults](../../../sdkconfig.defaults)) e manter margem de stack (`>= 1024 B`).
- **Limitação física do ESP32-S3:** `esp_light_sleep_start()` desliga o PHY da USB-Serial/JTAG (`!SOC_USB_SERIAL_JTAG_SUPPORT_LIGHT_SLEEP`). Validações elétricas de Light/Deep Sleep devem usar console **UART0 externo**.

### Diferenças entre Placas (Waveshare S3 × Waveshare C6 × SuperMini)
- **Nunca** habilitar `CONFIG_SYSTEM_HEADLESS_BENCH=y` nas builds da Waveshare S3 ou C6 (o modo bancada imprime senha WPA2 e PIN OTA no serial).
- **Nunca** gravar imagem com `CONFIG_SPIRAM_MODE_OCT=y` / `16MB QIO` no SuperMini (causa boot loop em `mspi_init`); use sempre `sdkconfig.supermini` (4 MB DIO / 2 MB Quad PSRAM).
- **Nunca** gravar `.bin` de **ESP32-S3 (`chip_id 0x0009`)** em **ESP32-C6 (`chip_id 0x000D`)** ou vice-versa — o `ota_service` e `tools/ota_tool.py --chip` bloqueiam a troca automaticamente.
- No **ESP32-C6** (~512 KB SRAM sem PSRAM), evite manter BLE e Wi-Fi ativos simultaneamente; use `buffer_size = 320×20` double-buffer (`~25.6 KB` DMA) e mantenha `CONFIG_MBEDTLS_DYNAMIC_BUFFER=y`.

---

## 4. Checklist Rápido de Hardware

- [ ] Polaridade do conector **MX1.25** conferida com multímetro antes de plugar a LiPo 802040.
- [ ] Corrente de carga do **ETA6098** compatível com `700 mAh` (ideal `<= 350 mA`, máx. `<= 700 mA`).
- [ ] Bateria protegida contra sol direto/calor > `45 °C` em carga e sem sinais de inchaço.
- [ ] Leitura de `bsp_battery_get_voltage()` executada antes de ligar Wi-Fi (conflito `ADC2_CH1`).
- [ ] Rádios BLE/Wi-Fi em *reference counting* (`refcount == 0` fora de uso) e NVS sem gravação em loop.
- [ ] Cartão microSD **High Endurance** e proteção `storage_service_sdcard_lock()` em todo acesso.
