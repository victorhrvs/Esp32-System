# Perfil Isolado — Waveshare ESP32-C6-Touch-LCD-1.47

Este perfil permite compilar, gravar via USB e atualizar via OTA na placa **Waveshare ESP32-C6-Touch-LCD-1.47** (`ESP32-C6FH8`, 8 MB Flash, sem PSRAM) **sem alterar** o `sdkconfig` nem a pasta `build/` do perfil principal ESP32-S3.

> [!IMPORTANT]
> **Nunca** execute `idf.py set-target esp32c6` na raiz do projeto, pois isso sobrescreveria a configuração do ESP32-S3. Use sempre `-B build_c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build_c6/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.esp32c6`.

> [!TIP]
> Para instalação rápida sem compilar, use os binários pré-compilados **`esp32-c6-touch-lcd-1.47-<versao>-merged.bin`** (1ª gravação USB em `0x0`) e **`esp32-c6-touch-lcd-1.47-<versao>-ota.bin`** (atualização OTA) na área de [Releases do GitHub](https://github.com/victorhrvs/Esp32-System/releases) ou gere ambos localmente com `.\tools\release.ps1 -Version vX.Y.Z`.

---

## 1. Resumo de Hardware (ESP32-C6 vs. S3)

* **SoC:** `ESP32-C6FH8` (single-core RISC-V @ `160 MHz`), `8 MB` Flash DIO, **sem PSRAM** (`~512 KB` SRAM interna).
* **Partições:** `partitions_esp32c6.csv` (`ota_0` **3584 KB** + `ota_1` **3584 KB** + `coredump` 64 KB, rollback habilitado).
* **Display / Touch:** JD9853 (`172×320`, gap `Y=34`, SPI `80 MHz`, `SCL=1`, `MOSI=2`, `MISO=3`, `CS=14`, `DC=15`, `RST=22`, `BL=23`) e AXS5106L (`I2C0`, `SDA=18`, `SCL=19`, `RST=20`, `INT=21`).
* **Buffer LVGL DMA:** `320×20` double-buffer (`~25.6 KB` internos).
* **microSD:** **SDSPI** compartilhando o `SPI2_HOST` do LCD (`CS=GPIO4`, `/sdcard`).
* **Botão BOOT (Home):** `GPIO9`.
* **Bateria (ADC):** `ADC_UNIT_1` / `ADC_CHANNEL_0` (`GPIO0`, divisor `3.0x`) — funciona mesmo com Wi-Fi ligado.
* **Chip ID OTA:** `0x000D` (bloqueia acidentalmente imagens de ESP32-S3 `0x0009`).

---

## 2. Build e Primeira Gravação (USB)

No **PowerShell 5.1**:

```powershell
# 1. Build isolada em build_c6/
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py -B build_c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build_c6/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.esp32c6 build

# 2. Flash inicial + monitor (ajuste COMx para sua porta)
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py -B build_c6 -p COMx flash monitor
```

---

## 3. Build, Upload e Monitoramento via OTA

Com a tela **Atualizacao OTA** aberta na Waveshare ESP32-C6-Touch-LCD-1.47:

```powershell
# Build + Flash OTA + Monitor de logs Wi-Fi (valida chip_id 0x000D e limite 3584 KB)
.\tools\ota.ps1 -C6 -Ssid "ESP32-OTA-XXXX" -Pass "SUA_SENHA" -Pin "123456"

# Somente build do perfil C6 via script
.\tools\ota.ps1 -C6 -Build
```

---

## 4. Cuidados Operacionais no ESP32-C6

* Como o C6 não tem PSRAM, evite manter BLE e Wi-Fi ativos ao mesmo tempo (os serviços do sistema já são sob demanda via `acquire`/`release` e a tela de OTA encerra o app ativo automaticamente).
* Como LCD e microSD compartilham o mesmo barramento `SPI2_HOST`, escritas intensas no cartão podem gerar pequenas pausas visuais no refresh da tela; use cartão *High Endurance* e mantenha `storage_service_sdcard_lock()`.
