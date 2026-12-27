# Mapeamento de Origem — `app_obd2` (ESP32-S3 ↔ ESP32-C6 ↔ Android)

## Caminhos-Base

* **Repositório atual (ESP32-S3):** `d:\Programas\2026\esp32-s3-touch-lcd-1.47\system\`
* **Projeto de origem (ESP32-C6, somente leitura):** `D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan\`
* **Companion Android (no workspace):** `d:\Programas\2026\esp32-s3-touch-lcd-1.47\system\other_projects\AutoMonitor\`

---

## 1. Mapeamento S3 → C6 (Código e Testes)

| Arquivo no ESP32-S3 | Equivalente no Projeto C6 | Testes Unity no C6 | Notas de Port / Escopo |
| :--- | :--- | :--- | :--- |
| `apps/app_obd2/src/obd_reader.c` | `components/business_logic/src/obd_reader.c` | `components/business_logic/test/test_obd_parser.c`<br>`components/business_logic/test/test_obd_car_wake.c` | Init ELM327, decoding de PIDs, filtro de erros ELM, cálculo de consumo, prioridade e `CAR_STATE_ON/OFF`. |
| `apps/app_obd2/src/efficiency_model.c` | `components/business_logic/src/efficiency_model.c` | `components/business_logic/test/test_efficiency_model.c` | Curva quadrática Civic LX 2005, faixa ideal de TPS, trilha temporal 0–10 s, histerese de eixos e acumulador de viagem. |
| `apps/app_obd2/src/obd_logger.c` | `components/business_logic/src/obd_logger.c` | `components/business_logic/test/test_obd_logger.c` | CSV por ciclo de ignição, rename pós time sync, limpeza por limiar no microSD e upload HTTPS Apps Script. |
| `apps/app_obd2/src/obd_dash_screen.c` | `components/ui/src/ui_manager.c`<br>`components/ui/src/screens/sim_dash_screen.c` | `components/ui/test/test_ui_manager.c` | No S3, real e simulação compartilham a mesma tela via toggle `Modo Simulação`. |
| `apps/app_obd2/src/obd_efficiency_screen.c` | `components/ui/src/screens/efficiency_screen.c` | `components/ui/test/test_efficiency_screen.c` | Gráfico curva esperada vs. trilha 0–10 s + barra vertical de TPS com faixa ideal `[ ]`. |
| `apps/app_obd2/src/obd_speed_screen.c` | `components/ui/src/screens/speed_screen.c` | `components/ui/test/test_speed_screen.c` | Velocímetro hero + resumo de indicadores + alerta crítico piscante de arrefecimento. |
| `apps/app_obd2/src/obd_settings_screen.c` | `components/ui/src/screens/test_screen.c` | — | Utilitários/diagnóstico adaptados para `Config. OBD2` com suporte HID. |
| `apps/app_obd2/src/obd_storage.c` | *(novo no S3; defaults em `apps/app_obd2/include/obd2_config.h.example` e `obd2_config_loader.h`)* | — | Persistência NVS de opções e offsets do `app_obd2`. **Não** ler nem commitar `obd2_config.h` nem C6 `main/app_config.h`. |
| `components/services/phone_sync/src/phone_sync.c` | `components/business_logic/src/speed_source.c` | `components/business_logic/test/test_speed_source.c` | Somente o ramo de GPS do smartphone (velocidade direta ou Haversine). Sem GPS físico e sem IMU. |
| `components/services/bluetooth/src/ble_service.c` | `components/services/bluetooth/src/ble_service.c` | `components/services/bluetooth/test/test_ble_service.c` | Servidor GATT `0xFF50..0xFF54`, advertising `"ESP32C6-Scanner"`, cliente GATT OBD2 e shutdown NimBLE em duas fases. |
| `components/services/wifi/src/wifi_service.c` | `components/services/wifi/src/wifi_service.c` | `components/services/wifi/test/test_wifi.c` | Wi-Fi sob demanda, redes conhecidas e fallback SNTP quando o celular não sincroniza o relógio. |
| `components/core/src/system_info_screen.c` | `components/ui/src/screens/system_info_screen.c` | — | Cabeçalho com ícone `LV_SYMBOL_GPS` de 3 estados (sem GPS / aguardando / fix válido). |
| `main/main.c` | `main/main.c` | — | Apenas referência da ordem de boot; no S3 o `app_obd2` roda sob demanda via `app_manager`. |

---

## 2. Mapeamento do Companion Android (`AutoMonitor`)

Todos os caminhos abaixo são relativos a `other_projects/AutoMonitor/app/src/main/java/com/victorhs/automonitor/`:

| Arquivo Kotlin | Papel no Contrato com o ESP32-S3 |
| :--- | :--- |
| `BleBackgroundService.kt` | Cliente GATT de `0xFF50..0xFF54`, escrita de hora (`0xFF51`) e GPS (`0xFF52`), assinatura de notificações OBD2 (`0xFF53`) e wake (`0xFF54`). |
| `ObdData.kt` | Modelo de telemetria OBD2 recebida via notificação `0xFF53`. |
| `DashboardScreen.kt` | Exibição da telemetria OBD2 e estado da conexão no Android. |
| `data/service/Esp32ProximityMonitor.kt` | Scan/filtro BLE por `"ESP32C6-Scanner"`, bonding e leitura do Service Data de wake. |
| `data/service/Esp32ProximityReceiver.kt` | Recepção de eventos de proximidade/advertising em background. |
| `data/service/AppWakeLauncher.kt` | Abertura/despertar do app ao detectar evento de ignição (`CAR_ON`). |
| `domain/usecase/FormatGpsSyncPayloadUseCase.kt` | Formatação do payload enviado para a característica `0xFF52`. |
| `domain/usecase/ResolvePhoneSpeedKmhUseCase.kt` | Regras de cálculo/priorização de velocidade do smartphone. |
| `domain/usecase/ParseBleWakeEventUseCase.kt` | Parsing do evento de wake (máscara `0x01` e sequência). |
| `domain/usecase/EvaluateAppWakeTriggerUseCase.kt` | Critério de disparo de despertar do app Android. |

**Documentos complementares no projeto C6 (`Artefatos/Guia de Desenvolvimento/Android App/`):**
* `appandroid.md`
* `appandroid-obd.md`
* `appandroid-timer.md`
* `appandroid-gradiente.md`

---

## 3. Invariantes Críticos para Checagem Rápida

### ELM327 e Civic LX 2005
* Sequência de inicialização ELM327: `ATZ`, `ATE0`, `ATSP3`, `0100`.
* Fórmula de consumo instantâneo (km/L): base `(map * rpm * 1.275) / (34446 * (iat + 273.15))`, com média móvel de **20 amostras (~10 s)**.
* Curva quadrática de eficiência esperada: $0.00001 v^2 + 0.178 v + 4.42$, com faixa ideal dinâmica de TPS conforme velocidade.
* Ciclo de prioridade de consumo: PIDs `0x0B` (MAP), `0x0C` (RPM), `0x0D` (Speed), `0x11` (TPS) + `0x0F` (IAT).
* Tensão da bateria lida via `ATRV` com offset calibrável em Volts.
* Detecção automática de estado do veículo (`CAR_STATE_ON` / `CAR_STATE_OFF`) pelas respostas da ECU.

### Interface Automotiva (LVGL 9.6 — 320×172)
* 4 barras verticais no Dashboard em `X = 40 / 120 / 200 / 280` (`Consumo 10s`, `Voltagem`, `Arrefecimento`, `IAT`).
* Alerta crítico piscante de líquido de arrefecimento em `> 102 °C` com período de **250 ms**.
* Borda azul de destaque no medidor priorizado e Dynamic Island de velocidade clicável no topo.
* Demais tokens visuais: `.agents/skills/lvgl-automotive-design/SKILL.md`.

### Logger CSV e Google Drive
* 1 arquivo CSV por ciclo de ignição; desativado enquanto em `Modo Simulação`.
* Renomeia automaticamente o arquivo ativo quando o relógio é sincronizado.
* Limiares de espaço no microSD: **384 MB** (limpeza de `.csv.uploaded` / auto-upload) e **64 MB** (limpeza crítica de pendentes).
* O scan BLE é pausado temporariamente durante upload HTTPS via Wi-Fi.

### Protocolo BLE GATT `0xFF50` e `phone_sync`
* Nome anunciado: `"ESP32C6-Scanner"`.
* UUIDs do serviço: `0xFF50` (serviço), `0xFF51` (sync de hora), `0xFF52` (GPS do celular), `0xFF53` (notify OBD2), `0xFF54` (wake `"CAR_ON:<seq>"`).
* Service Data no advertising de wake: `[0x50, 0xFF, wake, seq]`.
* Convenção de MAC no NimBLE: byte-order reverso na comparação de endereço do adaptador OBD2.
* Limite de conexões simultâneas configurado: `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=4`.
* Regras de velocidade GPS em `phone_sync`: `min_dt = 200 ms`, `max_gap = 15 s`, deadband `< 1.5 m && < 2.5 km/h -> 0`, teto `300 km/h`, timeout de validade `12 s`.

---

## 4. Módulos do C6 Explicitamente NÃO Importados para o S3

* `components/services/gps/*` (`gps_service`, `gps_parser`, `gps_assist`, `gps_strategy` — módulo GPS físico `ATGM336H`).
* `components/business_logic/src/speed_fusion.c` (fusão com IMU).
* `components/esp_bsp/bsp_qmi8658.*` (driver IMU `QMI8658`).
* `components/services/storage_service/src/gps_location_storage.c` (aiding de posição para GPS físico).
* `components/ui/src/screens/sim_dash_screen.c` como tela separada (substituído pelo toggle `Modo Simulação`).
