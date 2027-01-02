---
name: system-api
description: >-
  Catalogo centralizado de todos os recursos e APIs compartilhadas do sistema
  ESP32-S3-Touch-LCD-1.47 (Core/UI, Servicos sob demanda e HAL), com contratos
  de ciclo de vida, thread-safety, consumidores atuais e anti-padroes. Use
  sempre que consumir, criar, modificar ou remover APIs compartilhadas em
  components/core/, components/services/ ou components/drivers/system_hal/ — e
  mantenha esta skill atualizada sempre que qualquer recurso mudar.
---

# APIs e Recursos Compartilhados do Sistema (ESP32-S3)

Esta skill é o índice oficial de tudo o que o sistema oferece de forma compartilhada para **telas internas**, **serviços** e **aplicativos isolados (`apps/<app_id>/`)**.

Para assinaturas C exatas, structs, enums, constantes de capacidade/limite e hooks de teste/mock, consulte [Catálogo Completo de Assinaturas e Structs](./references/api-catalog.md).

> [!IMPORTANT]
> **Regra obrigatória de atualização:** sempre que qualquer recurso ou API compartilhada em `components/core/include/`, `components/services/*/include/` ou `components/drivers/system_hal/include/` for **criada, modificada, renomeada ou removida**, atualize **esta `SKILL.md` e [references/api-catalog.md](./references/api-catalog.md) na mesma tarefa**.
>
> **Gatilhos que exigem atualização imediata:**
> - Nova função pública, `struct`, `enum`, callback ou constante de limite em header público.
> - Novo recurso visual/UI compartilhado (ex.: modal, widget ou nova sub-tela `SHELL_SUBSCREEN_*`).
> - Mudança em contrato de ciclo de vida (`acquire`/`release`, mutex/lock, rotação temporária, thread-safety).
> - Novo consumidor (`apps/<app_id>/` ou tela do sistema) ou descontinuação/remoção de API.

---

## 1. Mapa de Recursos Compartilhados por Camada

### Core / UI (`components/core/include/`)

| Recurso | Header | O que oferece | Quem já consome hoje |
| :--- | :--- | :--- | :--- |
| **`shell_ui`** | [shell_ui.h](../../../components/core/include/shell_ui.h) | Navegação horizontal (`tileview`), pilha de sub-telas com **status bar unificada adaptativa sem `< Voltar`** (`SETTINGS`, `WIFI_CONFIG`, `BT_CONFIG`, `BLE_SCAN`, `ROTATION`, `THEMES`, `ADVANCED`, `APP_SETTINGS`, `OTA`, `GITHUB_OTA`, `WIFI_LOGS`, `SD_LOGS`), **troca ao vivo de tema** (`shell_ui_refresh_theme`), **teclado virtual único** (`shell_ui_show_keyboard`), **popup único de confirmação** (`shell_ui_show_confirm`), **visualizador modal paginado do SD** (`shell_ui_show_sd_files_modal`, 20/página, RAM `O(1)`), passkey BLE, cursor de mouse BLE, foco adaptativo e despacho HID | `main`, `settings_screen`, `bt_config_screen`, `rotation_screen`, `theme_screen`, `advanced_settings_screen`, `wifi_config_screen`, `ble_scan_screen`, `ota_screen`, `github_ota_screen`, `wifi_log_screen`, `sd_log_screen`, `system_info_screen`, `app_obd2`, `app_trackpad`, `app_twitch`, `pc_simulator` |
| **`ui_theme`** | [ui_theme.h](../../../components/core/include/ui_theme.h) | Registro extensível de temas do sistema em Flash (**0 B extra RAM**): `Grafite Fosco` (Soft UI monocromático ultra-leve, padrão, sem badge atrás dos ícones), `Clássico` (colorido atual com squircle badges) e `Grafite Escuro` (Soft UI noturno de baixo brilho), com persistência em NVS (`ui_theme`) | `shell_ui`, `launcher_screen`, `ui_flex_list`, `ui_status_bar`, `rotation_screen`, `theme_screen`, sub-telas de sistema |
| **`auto_rotate`** | [auto_rotate.h](../../../components/core/include/auto_rotate.h) | Lógica pura de rotação automática em 4 orientações (`0°/90°/180°/270°`) via acelerômetro (filtro de placa deitada, janela anti-choque, histerese angular e debounce) | `main` (`screen_power_task` + `bsp_qmi8658`) |
| **`ui_keyboard`** | [ui_keyboard.h](../../../components/core/include/ui_keyboard.h) | Teclado virtual sob demanda em `lv_layer_top()` (**0 B RAM em repouso**), 4 modos (`TEXT`, `PASSWORD` com olho, `NUMBER`, `HEX_MAC`), auto-paisagem para `TEXT`/`PASSWORD` em modo vertical, **feedback visual de toque (destaque azul + bolha ampliada `42 px` acima do dedo + deslize entre teclas antes de soltar + repetição apenas em `Backspace`)**, validação/sanitização pura e entrada física HID + Gamepad | `shell_ui`, `wifi_config_screen`, `app_twitch`, `app_youtube` (apps devem chamar via `shell_ui_show_keyboard`) |
| **`ui_flex_list`** | [ui_flex_list.h](../../../components/core/include/ui_flex_list.h) | Lista vertical flex padrão (substitui `lv_list_*`), switches com **linha inteira clicável** (`ui_flex_list_add_switch` / `ui_flex_list_bind_switch_row`), `ui_flex_list_refresh_theme()` e compatível com ordem de foco HID | `system_info_screen`, `settings_screen`, `bt_config_screen`, `rotation_screen`, `theme_screen`, `wifi_config_screen`, `ble_scan_screen`, `app_obd2`, `app_trackpad`, `app_twitch`, `app_clock` |
| **`ui_status_bar`** | [ui_status_bar.h](../../../components/core/include/ui_status_bar.h) | Barra de status unificada monocromática (`#0F131C`, `GPS · SD · BT · Wi-Fi · Bateria` sem borda/pílula; curva LiPo 1S de 9 pontos; verde `#00B865` carregando, vermelho `#E53935` quando `<= 20%` ou `<= 3.45 V`; modos `LAUNCHER_H`, `LAUNCHER_V`, `TITLE`, `CLOCK_ONLY`) | `launcher_screen`, `system_info_screen`, `shell_ui` (todas as sub-telas) |
| **`ui_fonts`** | [ui_fonts.h](../../../components/core/include/ui_fonts.h) | Fontes Montserrat `10/12/14/16 px` (`ui_font_10..16`) com fallback automático para **Latin-1 (`0x00A0–0x00FF`)** (acentos PT-BR, `ç`/`Ç` e `°`) em Flash (**0 B RAM**) | Todo o sistema (`components/core/`) e todos os apps (`apps/*/`) |
| **`app_manager`** | [app_manager.h](../../../components/core/include/app_manager.h) | Registro/ciclo de vida isolado (`app_desc_t`, **1 app ativo**, até `12` apps e `6` páginas/app), `app_runtime_api_t` (sair, atividade, página, config. do app, orientação `APP_ORIENTATION_*`, multitouch) e gatilhos automáticos (`app_trigger_t`, até `8`) | `main`, `shell_ui`, `app_clock`, `app_obd2`, `app_trackpad`, `pc_mocks` |
| **`hid_input`** | [hid_input.h](../../../components/core/include/hid_input.h) | Modelo unificado de ações (`hid_action_t`, `hid_event_t`), hierarquia determinística de `BACK`, foco 2D, deadzone/repeat de analógico e parsers boot-protocol (teclado ações + `hid_kbd_parse_chars` ASCII, mouse, gamepad) | `main`, `shell_ui`, `ui_keyboard`, `pc_hid_input` |
| **`screen_power`** | [screen_power.h](../../../components/core/include/screen_power.h) | Regra pura de energia da tela (`SCREEN_POWER_DEFAULT_TIMEOUT_MS = 30 s`, pré-escurecer, `Light`/`Deep Sleep`, fallback `Light` com app aberto, bloqueio com rádios ativos, imune a wraparound `uint32_t`) | `main` (`screen_power_task`), `rotation_screen` |
| **`power_guard`** | [power_guard.h](../../../components/core/include/power_guard.h) | Proteção pura para LiPo 1S 802040 (2 fios, sem NTC): histerese de bateria baixa (`<= 3.45 V` limita brilho `40%`, sai `>= 3.55 V`), corte automático Deep Sleep (`<= 3.30 V` por `10 s`, suprimido em carga/OTA/USB-only `< 2.0 V`), proteção térmica (`>= 65 °C` limita `50%`, sai `<= 60 °C`; `>= 75 °C` por `10 s` Deep Sleep mesmo em carga, suprimido em OTA) | `main` (`screen_power_task`) |
| **`power_telemetry`** | [power_telemetry.h](../../../components/core/include/power_telemetry.h) | Telemetria pura de bateria e consumo estimado por componente (`CPU`, `LCD/Backlight`, `Wi-Fi STA/AP`, `BLE`, `IMU`, `SD`, `Light Sleep`), `mV/h` real fora de carga e formatação para `Power:` no log e `power_*.csv` (zero alocação dinâmica) | `main` (`screen_power_task`) |

### Serviços Sob Demanda (`components/services/*/include/`)

| Recurso | Header | O que oferece | Quem já consome hoje |
| :--- | :--- | :--- | :--- |
| **`ble_service`** | [ble_service.h](../../../components/services/bluetooth/include/ble_service.h) | NimBLE *ref-counted* (`acquire`/`release`), scan/conexão, **BLE HID Host** (HOGP, até `2` conexões, auto-reconnect), servidor GATT `0xFF50` (Android AutoMonitor `0xFF51..0xFF55` + `ble_wake_result_t` + PIN da sessão Wi-Fi em `0xFF55`), cliente GATT OBD2 (ELM327, detecção `OBDII`/`ODBII` e segurança), modo exclusivo **BLE HID Peripheral Mouse/Trackpad** (`0x1812`) e pausa de scan para Wi-Fi | `main`, `ble_scan_screen`, `settings_screen`, `phone_sync`, `app_obd2`, `app_trackpad`, `supermini_bench` |
| **`wifi_service`** | [wifi_service.h](../../../components/services/wifi/include/wifi_service.h) | Wi-Fi *ref-counted* (`acquire`/`release`), STA (`connect`, `connect_known_networks` priorizando NVS → fallback `system_config.h`), `scan` (até `16` APs, mock no PC), `test_connect`, SoftAP WPA2 e coordenação de relógio (BLE prioritário + fallback SNTP + sync sob demanda `wifi_service_request_sntp_sync_now()`) | `wifi_config_screen`, `ota_service`, `app_obd2` (upload Drive), `app_clock`, `phone_sync` |
| **`phone_sync`** | [phone_sync.h](../../../components/services/phone_sync/include/phone_sync.h) | *Ref-counted* + toggle persistente de boot, integração Android AutoMonitor (status/velocidade/coordenadas GPS do celular, limite R-19/distância de radar via `0xFF52`, sync de hora + `last_ts`, notificações OBD CSV, wake `CAR_ON` com `phone_sync_trigger_wake_ex()`, publicação do PIN Wi-Fi em `0xFF55`, `phone_sync_observer_t`) | `main`, `settings_screen`, `system_info_screen`, `ota_service`, `app_obd2`, `supermini_bench`, `pc_ble_bridge` |
| **`storage_service`** | [storage_service.h](../../../components/services/storage_service/include/storage_service.h) | Montagem/formatação/capacidade do microSD (`/sdcard`), mutex recursivo `storage_service_sdcard_lock/unlock`, restauração offline de relógio (`max(SD + 1s, NVS)`) e hook `storage_service_set_ops` | `main`, `settings_screen`, `shell_ui`, `sd_log_service`, `ota_service`, `app_obd2` (`obd_logger`), `system_hal` |
| **`sd_log_service`** | [sd_log_service.h](../../../components/services/storage_service/include/sd_log_service.h) | Tee central único de `esp_log_set_vprintf` (com `mirror_sink` para Logs Wi-Fi sem conflito), gravação assíncrona em `/sdcard/logs/` (`sys_*.log` + `power_*.csv` de bateria, ring buffer `16 KB` S3 / `8 KB` C6, prefixo `[HH:MM:SS]`, strip ANSI, rotação `512 KB`, retenção `10 MB`, renomeio pós-sync, medição do tempo de flush SD, anti-reentrância e pausa durante formatação) | `main`, `sd_log_screen`, `advanced_settings_screen`, `ota_service`, `ota_github`, `phone_sync`, `wifi_service` |
| **`system_config_storage`** | [system_config_storage.h](../../../components/services/storage_service/include/system_config_storage.h) | Persistência NVS (`sys_cfg`): rotação, auto-rotação (`auto_rot`), brilho, tema visual (`ui_theme`), timeout de tela (`scr_tout`), pré-escurecer (`pre_dim`), modo de sono (`sleep_md`), status bar (`sb_batpct`/`sb_hidein`), auto-reconnect HID, boot `phone_sync`, logs no SD (`sd_log_en`/`sd_log_seq`), senha WPA2 fixa por placa (`ap_pass`), último epoch válido (`last_ts`), até `4` HIDs pareados e até `4` redes Wi-Fi (`SSID` + senha) | `main`, `settings_screen`, `rotation_screen`, `ui_theme`, `ui_status_bar`, `wifi_config_screen`, `wifi_service`, `ble_service`, `phone_sync`, `storage_service`, `sd_log_service`, `ota_service`, `app_obd2`, `pc_mocks` |
| **`system_config_loader`** | [system_config_loader.h](../../../components/services/storage_service/include/system_config_loader.h) | Seleciona `system_config.h` local (segredos fora do Git) ou `system_config.h.example` como fallback seguro | `main`, `wifi_service`, `phone_sync` |
| **`ota_service`** | [ota_service.h](../../../components/services/ota_service/include/ota_service.h), [ota_github.h](../../../components/services/ota_service/include/ota_github.h) | Servidor HTTP local OTA + stream de logs Wi-Fi + download de logs SD (`/sdlogs*`) via SoftAP WPA2 com senha fixa por placa + PIN efêmero publicado em `0xFF55` (bloqueio após 5 falhas, validação de header `288 B`, trava de bateria `>= 3.5 V`, ring buffer `16 KB`, modo one-shot pós-OTA) **e** cliente OTA online via GitHub Releases (`ota_github_*`: consulta estável ou pré-lançamento com parser JSON streaming `O(1)` RAM, download HTTPS com redirect isolado por hop, validação de cabeçalho/chip S3 vs C6 e SHA-256 via `esp_ota_end()`) | `main`, `shell_ui`, `ota_screen`, `github_ota_screen`, `wifi_log_screen`, `sd_log_screen`, `supermini_bench` |

### HAL (`components/drivers/system_hal/include/`)

| Recurso | Header | O que oferece | Quem já consome hoje |
| :--- | :--- | :--- | :--- |
| **`system_hal`** | [system_hal.h](../../../components/drivers/system_hal/include/system_hal.h) | Telemetria desacoplada do chip (nome, MHz, temperatura, RAM interna, PSRAM, Flash, SD montado/livre, tensão e estado híbrido de carga da bateria, motivo do último reset `reset_reason_str` + `system_hal_reset_reason_to_str()`) com `system_hal_set_provider()` para mocks/testes | `main`, `ui_status_bar`, `system_info_screen`, `ota_service`, `pc_mocks` |

---

## 2. Contratos Obrigatórios de Uso Seguro

1. **Reference counting simétrico (`ble_service`, `wifi_service`, `phone_sync`):** todo `*_acquire()` bem-sucedido deve ter exatamente um `*_release()` correspondente — inclusive em caminhos de erro, `on_stop()` e `deinit()`. Tasks assíncronas que usam rádio devem segurar um `acquire()` próprio até o final da task.
2. **Thread LVGL (`lvgl_port_lock()` / `lvgl_port_unlock()`):** todas as APIs visuais (`shell_ui_*`, `ui_keyboard_*`, `ui_flex_list_*`) só podem rodar na thread LVGL ou protegidas por `lvgl_port_lock()`. Nunca execute `vTaskDelay` ou I/O bloqueante (scan Wi-Fi, formatação SD, HTTP) em callbacks LVGL.
3. **Concorrência microSD:** serialize qualquer leitura/escrita/listagem em `/sdcard` com `storage_service_sdcard_lock()` / `storage_service_sdcard_unlock()`.
4. **Conflito hardware `ADC2 × Wi-Fi`:** leia a tensão de bateria via `system_hal_get_info()` **antes** de ativar o `wifi_service` (no ESP32-S3, o rádio Wi-Fi ocupa o `ADC2`).
5. **Reentrância do teclado de sistema:** `shell_ui_show_keyboard()` copia o texto, destrói o overlay e restaura orientação temporária **antes** de chamar o callback — permitindo encadear dois teclados seguidos (ex.: SSID → Senha) com segurança.
6. **Preservação de Flash/NVS e RAM:** nunca chame `system_config_save_*` / `upsert_*` dentro de timers/loops; aloque contexto de apps no `on_start()` e libere tudo no `on_stop()`.

---

## 3. Anti-Padrões (O que NÃO fazer)

* Não chamar `esp_lcd_*`, `gpio_*`, `nvs_*`, `driver/adc*` ou `esp_wifi_*` diretamente em `components/core/` ou `apps/<app_id>/` quando existir serviço compartilhado.
* Não inicializar `ble_service` ou `wifi_service` no boot sem demanda do usuário/configuração explícita.
* Não criar `lv_keyboard` ou `lv_list_*` próprios dentro de apps — use `shell_ui_show_keyboard()` e `ui_flex_list_*`.
* Não importar headers de outro app dentro de `apps/<app_id>/`.
* Não iniciar tarefas em background usando Wi-Fi/BLE sem `acquire()` próprio e guarda de ciclo de vida (ex.: contador de geração) antes de tocar widgets LVGL.
