# ESP32-S3 Modular System & Launcher

Sistema leve em **ESP-IDF v6.1.1 + LVGL 9.6** para a placa **Waveshare ESP32-S3-Touch-LCD-1.47** (`320×172` px, ESP32-S3R8, 16 MB Flash, 8 MB OPI PSRAM, LCD JD9853, Touch AXS5106L, microSD SDMMC 4-bit).

## Arquitetura

- `components/core/` — Framework de aplicativos (`app_manager`), `shell_ui`, `launcher_screen`, `system_info_screen`, `settings_screen`, `ble_scan_screen`, `ui_flex_list`, `screen_power`.
- `components/services/` — Serviços sob demanda (`bluetooth`, `wifi`) com *reference counting* e persistência (`storage_service`).
- `components/drivers/system_hal/` — Abstração de hardware do sistema (chip, temperatura, RAM/PSRAM, Flash, SD, bateria).
- `components/esp_bsp/` — Pinout e inicialização da placa Waveshare ESP32-S3-Touch-LCD-1.47 (`bsp_pins.h`).
- `components/esp_lcd_jd9853/` e `components/esp_lcd_touch_axs5106/` — Drivers LCD/Touch portados e endurecidos.
- `apps/<app_id>/` — Cada aplicativo isolado em sua própria pasta, com `include/`, `src/` e `test/`.
- `pc_simulator/` — Simulador nativo Windows LVGL 9.6 (`LV_USE_WINDOWS`) rodando o `core` e os apps reais.
- `unity-app/` — Suíte de testes unitários Unity para `esp32s3`.

## Navegação

- **Launcher**: páginas horizontais (3 cards/página) + `System Info` na extrema direita.
- **Aplicativo ativo**: `[0: Sair do App] <-> [1..N: Páginas do App] <-> [N+1: System Info]`.
  - Na página 1 do app, arrastar para a direita abre a tela de aviso para sair (tocar sai para o Launcher; arrastar de volta para a esquerda retorna ao app **sem pausar ou resetar**).
- **Sub-telas empilhadas** (`System Info -> Configurações -> Sincronizar Bluetooth / Config. do App`): botão `< Voltar` ou swipe para a direita volta 1 nível.
- **Botão físico `BOOT` (GPIO0)**: toque curto retorna ao Launcher.

## Comandos

```powershell
# Build ESP32-S3
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py set-target esp32s3; idf.py build

# Build suíte Unity (Waveshare 16 MB)
cd unity-app
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py set-target esp32s3; idf.py build

# Build suíte Unity no ESP32-S3 SuperMini (4 MB, sem PSRAM) — veja unity-app/README.md
cd unity-app
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.supermini build

# OTA local + Logs Wi-Fi (build + upload + monitor) — veja tools/README.md
.\tools\ota.ps1

# OTA A/B real no ESP32-S3 SuperMini (4 MB, modo headless) — veja SUPERMINI_OTA.md
.\tools\ota.ps1 -SuperMini

# Simulador Windows
.\pc_simulator\run.ps1 -Rebuild
.\pc_simulator\run.ps1 -SmokeTest
```
