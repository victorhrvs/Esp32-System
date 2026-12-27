---
name: app-obd2
description: >-
  Orienta a manutencao, depuracao, evolucao e verificacao do aplicativo
  apps/app_obd2/ (OBD2 Civic LX 2005, ELM327, consumo/eficiencia, telas de
  conducao, logger CSV/Google Drive), do servico phone_sync e da integracao
  BLE GATT 0xFF50 com o app Android AutoMonitor. Use sempre que houver duvidas
  sobre o comportamento esperado de qualquer funcionalidade do app_obd2, devendo
  consultar o projeto de origem em
  D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan\.
---

# Aplicativo `app_obd2` (Referência de Origem C6)

O aplicativo `apps/app_obd2/` e a comunicação Android (`phone_sync` + GATT `0xFF50`) deste sistema **ESP32-S3** foram portados do projeto standalone **ESP32-C6**:

* **Projeto de origem (somente leitura):** `D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan\`
* **Companion Android (no workspace):** `other_projects/AutoMonitor/`
* **Mapeamento completo de arquivos e invariantes:** [references/source-mapping.md](./references/source-mapping.md)

---

## 1. Regra Obrigatória de Consulta ao Projeto de Origem

Sempre que houver **qualquer dúvida** sobre o comportamento esperado do `app_obd2` — fórmulas de consumo ou curva de eficiência, inicialização/polling/filtros ELM327, cálculo de tensão `ATRV`, prioridades de sensores, estados `CAR_STATE_ON/OFF`, layout/cores/alertas das telas LVGL, logger CSV, gestão de espaço no microSD, upload para Google Apps Script ou protocolo GATT `0xFF50..0xFF54` — **consulte o projeto de origem no C6 antes de assumir, inventar ou alterar código**.

* **Não modifique** arquivos em `D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan\`; ele é fonte de referência somente leitura.
* **Leia também os testes Unity do C6** correspondentes ao módulo investigado para confirmar regras de negócio e casos de fronteira.
* **Cruze com `other_projects/AutoMonitor/`** sempre que a dúvida envolver o lado Android (UUIDs, payload de GPS/hora, despertar por advertising ou bonding).

---

## 2. Procedimento em Caso de Dúvida

1. **Localize o módulo equivalente** na tabela de [references/source-mapping.md](./references/source-mapping.md).
2. **Leia a implementação e o teste Unity no projeto C6** (sem ler nem expor segredos de `main/app_config.h`).
3. **Verifique as diferenças arquiteturais S3 vs. C6** listadas na Seção 4 antes de portar qualquer detalhe.
4. **Se envolver BLE `0xFF50..0xFF54`, wake ou GPS do celular**, confirme o contrato em `other_projects/AutoMonitor/`.
5. **Implemente na camada correta** (Sistema vs. App, Seção 3) e execute a validação da Seção 5.

---

## 3. Fronteira Sistema vs. Aplicativo

| Camada | Diretórios / Arquivos no ESP32-S3 | Responsabilidades |
| :--- | :--- | :--- |
| **Sistema** | `components/services/bluetooth/`<br>`components/services/phone_sync/`<br>`components/services/wifi/`<br>`components/services/storage_service/`<br>`components/core/src/system_info_screen.c`<br>`components/core/src/settings_screen.c` | Servidor GATT Android `0xFF50..0xFF54` (`"ESP32C6-Scanner"`), Service Data de wake `[0x50, 0xFF, wake, seq]`, cliente GATT OBD2 com back-off/timeout, refcount e cálculo de velocidade GPS do celular (direta ou Haversine), Wi-Fi + fallback SNTP, mutex recursivo do SD (`storage_service_sdcard_lock/unlock`), ícone `LV_SYMBOL_GPS` de 3 estados no `System Info`, toggle `"Sincronizar Android"` em Configurações. |
| **Aplicativo** | `apps/app_obd2/` | Polling/decodificação ELM327, detecção `CAR_STATE_ON/OFF`, priorização de PIDs, modelo de eficiência Civic LX 2005, logger CSV e upload HTTPS para Google Apps Script, telas de condução (3 páginas) + `Config. OBD2`, persistência NVS de opções do OBD2. |

---

## 4. Diferenças Arquiteturais Obrigatórias (O Que NÃO Copiar do C6)

* **Sem GPS físico e sem IMU:** não porte `ATGM336H`, `gps_service`, `gps_assist`, `gps_location_storage`, `QMI8658` ou `speed_fusion`. No S3 a velocidade vem **exclusivamente** do GPS do smartphone via `phone_sync` (`0xFF52`).
* **Ciclo de vida isolado (`app-management`):** aloque todo o contexto e adquira serviços em `on_start()` e libere **tudo** em `on_stop()` (tasks, timers LVGL, `ble_service_release()`, `phone_sync_release()`, `lv_style_reset()`). Não inicialize o `app_obd2` no boot.
* **Concorrência NimBLE sem deadlock:** nunca mantenha `s_ps_mutex` ao chamar `ble_service_*` e nunca mantenha `s_ble_mutex` durante `nimble_port_stop()` ou chamadas de advertising (use o padrão de duas fases `prepare_deinit_locked()` / `finish_deinit_unlocked()`).
* **3 páginas + `Modo Simulação`:** não crie telas duplicadas `SCREEN_SIM_DASH` / `SCREEN_SIM_EFFICIENCY` como no C6; o S3 usa um único conjunto de 3 páginas controlado pelo toggle `Modo Simulação` em `Config. OBD2`.
* **Navegação multi-entrada (`hid-input-navigation`):** todas as telas, popups e itens em `Config. OBD2` devem funcionar com touch, teclado, mouse e joystick/gamepad.
* **Higiene de segredos:** nunca imprima, copie ou commite `apps/app_obd2/include/obd2_config.h`, `components/services/storage_service/include/system_config.h` ou `D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan\main\app_config.h`. Consulte e edite apenas os templates `*.h.example` e os loaders `*_loader.h`.

---

## 5. Validação Obrigatória Após Alterações

Seguindo `.agents/skills/testing-validation/SKILL.md`:

1. **Build principal (zero warnings nos arquivos do projeto):**
   ```powershell
   . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build
   ```
2. **Testes unitários Unity (`unity-app`):** incluir `app_obd2` e `phone_sync` (e `bluetooth`/`wifi`/`storage_service` se tocados).
3. **Simulador de PC (fluxo visual, navegação HID e leak check):**
   ```powershell
   .\pc_simulator\run.ps1 -Rebuild -SmokeTest
   ```
