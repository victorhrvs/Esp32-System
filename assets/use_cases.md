# Auditoria de Casos de Uso — C6 (`simple-project-ble-scan`) vs. Projeto Atual

- **Repositório de referência (somente leitura):** `D:\Programas\2026\esp32-c6-touch-lcd-1.47\simple-project-ble-scan` (`HEAD` na branch `dev`, commit `67ee7b1`, 72 commits analisados)
- **Projeto auditado:** `d:\Programas\2026\esp32-s3-touch-lcd-1.47\system`
- **Escopo:** Apenas casos de uso **Parcialmente implementados** e **Não implementados** estão detalhados abaixo; casos já completos entram apenas no resumo numérico. Recursos que exigem hardware extra opcional do C6 (`ATGM336H` / fusão `QMI8658`) estão isolados em seção própria ao final.

## Resumo Numérico

| Categoria | Quantidade |
| --- | :---: |
| Total de casos de uso mapeados no C6 (`dev` @ `67ee7b1`) | **36** |
| Completos no projeto atual (omitidos do detalhamento) | **16** |
| Parcialmente implementados (portáveis) | **11** |
| Não implementados (portáveis) | **4** |
| Não implementados — Dependentes de Hardware Extra / Opcional C6 | **5** |

---

## 1. Comunicação e Leitura OBD2 (ELM327 / BLE)

### UC-OBD-01 — Descoberta dinâmica de PIDs suportados (`0100`) e logging de PIDs de baixa prioridade
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Sequência ELM327 (`ATZ -> ATE0 -> ATSP3 -> 0100 -> settle`), polling rotativo de 8 PIDs de baixa prioridade (`01, 03, 04, 06, 07, 0E, 15, 1C`) e decodificação em `obd_reader_decode_clean_response()`.
- **Subitens faltantes:**
  - [ ] Decodificar a máscara de bits `4100` (`parse_pid_00_response`) para manter flags `supported` por PID e pular PIDs não suportados pela ECU (ex.: PID `0x02`).
  - [ ] Gravar os PIDs de baixa prioridade (`0x01`, `0x03`, `0x04`, `0x06`, `0x07`, `0x0E`, `0x15`, `0x1C`) no CSV via `obd_logger_write_row()` dentro de `process_response_line()` em `apps/app_obd2/src/obd_reader.c` (hoje eles são decodificados e descartados no `default` do `switch`).
  - [ ] Reconhecer adaptadores OBD2 por nome (`OBDII` / `ODBII`) além do MAC configurado quando o usuário conecta manualmente pela tela de Busca BLE, iniciando segurança (`ble_gap_security_initiate`) quando necessário.
- **Referências C6:** `components/business_logic/src/obd_reader.c` (`obd_pids[]`, `parse_pid_00_response`, `query_next_low_priority`, `process_complete_response`), `components/services/bluetooth/src/ble_service.c` (`connect_discovered_device`, `BLE_GAP_EVENT_CONNECT`); commits `4072d8f`, `76c43ae`.

### UC-OBD-02 — Ciclo de vida do estado do veículo (`CAR_STATE_ON` / `CAR_STATE_OFF`) e efeitos colaterais
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Transição `OFF -> ON` ao receber frame `41xx`, `ON -> OFF` por inatividade da ECU, despertar do app Android ao ligar (`phone_sync_trigger_wake`), re-init periódico `ATZ` a cada 10 s quando `OFF` e manutenção da tela acesa enquanto `CAR_STATE_ON`.
- **Subitens faltantes:**
  - [ ] Resetar automaticamente os acumulados da viagem (`eff_tracker_reset_trip()`) na transição `CAR_STATE_OFF -> CAR_STATE_ON` (atualmente só zera manualmente em Config. OBD2).
  - [ ] Fechar/limpar o arquivo CSV ativo (`obd_logger_clear_active_file()`) em toda transição `CAR_STATE_ON <-> CAR_STATE_OFF` para separar cada ciclo de ignição em arquivo próprio.
  - [ ] Disparar automaticamente o upload de logs pendentes (`obd_logger_trigger_pending_uploads()`) ao transitar para `CAR_STATE_OFF`.
  - [ ] Evitar disparar wake do app Android quando o modo simulação estiver ativo e alinhar timeout de inatividade da ECU (`10 s` no C6 vs `15 s` no S3).
  - [ ] Enviar notificações BLE `0xFF53` de telemetria para o smartphone também durante o Modo Simulação (hoje `obd_task()` só notifica quando o adaptador OBD2 físico está `ready`).
- **Referências C6:** `components/business_logic/src/obd_reader.c` (`obd_reader_set_car_state`, `obd_reader_task`, `obd_sim_task`); commits `af094d9`, `3fca80d`, `ea80fe3`.

### UC-OBD-03 — Monitoramento por Watchdog (TWDT) nas tasks do `app_obd2`
- **Status:** `Não implementado`
- **Camada alvo:** `app_obd2`
- **O que falta implementar:**
  - [ ] Registrar `obd_task` (`apps/app_obd2/src/obd_reader.c`) e `logger_task` (`apps/app_obd2/src/obd_logger.c`) no Task Watchdog Timer (`esp_task_wdt_add(NULL)` / `esp_task_wdt_reset()`), pausando temporariamente o WDT apenas durante operações longas de limpeza/upload no SD.
- **Referências C6:** `components/business_logic/src/obd_reader.c` (`obd_reader_task`), `components/business_logic/src/obd_logger.c` (`obd_logger_task`, `flush_sd_batch`); commit `81d6486`.

---

## 2. Interface Gráfica de Condução (Dashboard, Eficiência e Velocímetro)

### UC-UI-01 — Elementos visuais completos da tela de Eficiência em Tempo Real (`obd_efficiency_screen`)
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Cabeçalho (`km/L`, pílula de delta, `10s`, Dynamic Island clicável, `VIAG`), grade com auto-escala, curva tracejada esperada do Civic LX 2005, marcador médio da viagem, segmentos da trilha 0–10s, clique no gráfico retornando ao Dashboard e barra de borboleta com colchetes verdes `[ ]` e linha média da viagem (com suporte adicional a modo vertical).
- **Subitens faltantes:**
  - [ ] Zonas translúcidas `ECO` (verde, acima da curva) e `Âmbar` (abaixo da curva) renderizadas em 4 fatias (`lv_draw_triangle`), rótulo `"ECO"` no canto superior esquerdo e legenda `"km/h"` abaixo do eixo X.
  - [ ] Marcadores circulares nos pontos históricos da trilha 0–10s com opacidade progressiva (`k_fade_opa`) além dos segmentos de linha.
  - [ ] Barra vertical de delta conectando o ponto vivo (`0s`) até a curva esperada, acompanhada das anotações `"0s"` na ponta e `"±X.X"` no ponto médio da barra.
  - [ ] Reposicionamento vertical dinâmico do rótulo `"IDEAL XX%"` acompanhando `ideal_throttle_pct` em modo paisagem (`map_tps_bar_y`).
  - [ ] Ocultar automaticamente a Dynamic Island de velocidade quando a velocidade não for válida (hoje permanece visível com `"--"`).
- **Referências C6:** `components/ui/src/screens/efficiency_screen.c` (`chart_draw_event_cb`, `efficiency_screen_update`, `efficiency_screen_update_speed`); commits `442ac8c`, `67ee7b1`.

### UC-UI-02 — Avisos de valor fora de escala, alerta piscante completo e reset de prioridade no Dashboard (`obd_dash_screen`)
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** 4 barras verticais com 11 ticks, interpolação contínua de cores, Dynamic Island clicável, borda azul 4 px na prioridade ativa, clique no Consumo abrindo Eficiência e alerta piscante acima de 102 °C.
- **Subitens faltantes:**
  - [ ] Exibir o valor numérico fora de escala no rótulo vermelho superior `lbl_warn` (ex.: `"104°C"`, `"15.8V"`), em vez de apenas `"!"` ou `"ALTA!"`.
  - [ ] Alternar também a cor do texto de valor (`lbl_val_temp`) e a cor do indicador da barra durante o piscar de alerta crítico de arrefecimento (`> 102 °C`).
  - [ ] Ocultar automaticamente a Dynamic Island no Dashboard quando o sinal de velocidade estiver inválido.
  - [ ] Limpar automaticamente a prioridade de sensor (`OBD_PRIORITY_NONE`) ao navegar para fora das telas de Dashboard/Eficiência (ex.: Velocímetro ou System Info).
- **Referências C6:** `components/ui/src/ui_manager.c` (`create_dashboard_ui`, `update_coolant_alert_colors_real`, `ui_manager_update_dashboard_data`, `select_screen_with_anim`), `components/ui/src/screens/sim_dash_screen.c`; commits `ff47d12`, `d1da9d5`, `fd4b639`, `b05bc18`.

### UC-UI-03 — Estado inativo por sensor individual no Velocímetro (`obd_speed_screen`)
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Leitura gigante de velocidade, 4 anéis/pontos de resumo OBD2, alerta piscante no anel de arrefecimento e toque na velocidade retornando ao Dashboard.
- **Subitens faltantes:**
  - [ ] Manter cinza inativo `(48,48,48)` cada ponto individual cujo sensor ainda não recebeu leitura válida (`consumption_pct == 0`, `voltage <= 5.0V`, `temp_pct == 0`, `iat_pct == 0`), mesmo após o OBD2 conectar (atualmente pinta com a cor do valor `0.0`).
  - [ ] Evitar redraws concorrentes durante a rolagem de transição entre páginas.
- **Referências C6:** `components/ui/src/screens/speed_screen.c`, `components/ui/src/ui_manager.c` (`ui_manager_update_dashboard_data`); commits `d1da9d5`, `b05bc18`.

---

## 3. Logger CSV, Cartão microSD e Sincronização em Nuvem (Wi-Fi / Drive)

### UC-LOG-01 — Formato completo do CSV, escrita em lote, streaming HTTP e fallback em RAM sem SD
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Gravação assíncrona por fila FreeRTOS em task dedicada (desativada em simulação), renomeação de arquivo após sync de relógio e upload HTTPS POST para Google Drive (Apps Script).
- **Subitens faltantes:**
  - [ ] Incluir colunas `LATITUDE,LONGTITUDE` (preenchidas via `phone_sync_get_coords()` com fallback configurável) e timestamp monotônico em segundos de alta precisão (`SECONDS`, `esp_timer_get_time()/1e6`) no formato de 7 colunas do C6 (hoje grava 5 colunas `timestamp,pid,desc,value,unit`).
  - [ ] Implementar escrita em lote (batch buffer de 1 KB com flush a cada 3 s + `fflush`/`fsync`) para reduzir desgaste e contenção no microSD (hoje abre e fecha o arquivo a cada linha).
  - [ ] Diferenciar arquivos gravados com carro desligado usando sufixo `" Desligado.csv"` (preservado na renomeação pós-sync via `obd_logger_build_renamed_path`) e aplicar URL-encoding (`%20`) no parâmetro `filename` do HTTPS POST.
  - [ ] Renomear o arquivo ativo sempre que houver discrepância de relógio `>= 3600 s` após sincronização (hoje só renomeia se o nome contiver `"unsynced"`).
  - [ ] Enviar arquivos no upload HTTPS em streaming por chunks de 2 KB (`perform_http_post_stream`) em vez de alocar o arquivo inteiro em RAM (hoje `perform_post_file` faz `malloc(sz)` e rejeita arquivos `> 256 KB`, crítico no ESP32-C6 sem PSRAM).
  - [ ] Implementar fallback de buffer circular em RAM (20 KB sob demanda, upload automático em 15 KB via `ram_upload_task`, descarte de 15 KB em estouro aos 19 KB) para continuar registrando quando não houver cartão microSD inserido.
- **Referências C6:** `components/business_logic/src/obd_logger.c` (`flush_sd_batch`, `handle_ram_row_append`, `ram_upload_task`, `perform_http_post_stream`, `handle_time_synced_internal`, `obd_logger_build_renamed_path`); commits `2925d55`, `f4c5ef6`, `03e23a9`.

### UC-LOG-02 — Restauração automática do relógio pelo último arquivo de log no microSD
- **Status:** `Não implementado`
- **Camada alvo:** `app_obd2` (ou `Sistema`)
- **O que falta implementar:**
  - [ ] No início do logger, se o ano do RTC for `< 2026` e o microSD estiver montado, varrer os nomes de arquivos de log, encontrar a data/hora mais recente e ajustar o relógio (`settimeofday`) para `latest_time + 1 s`, garantindo ordem cronológica monotônica mesmo sem conexão BLE ou Wi-Fi.
- **Referências C6:** `components/business_logic/src/obd_logger.c` (`obd_logger_restore_system_time`); commit `06dee59`.

### UC-LOG-03 — Limpeza seletiva FIFO de espaço no SD e upload não bloqueante em background
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2`
- **Já existe:** Limiares de espaço baixo (`384 MB`) e crítico (`64 MB`), exclusão de `.csv.uploaded`, disparo de upload em espaço baixo e exclusão de pendentes em espaço crítico protegendo o arquivo ativo.
- **Subitens faltantes:**
  - [ ] Excluir incrementalmente **apenas o arquivo mais antigo por iteração**, reavaliando o espaço livre até ficar acima de `384 MB` (atualmente `cleanup_sd_files()` apaga todos os `.csv.uploaded` e, em nível crítico, apaga todos os `.csv` pendentes de uma só vez).
  - [ ] Executar a checagem de espaço apenas ao abrir um novo arquivo de log, evitando chamar `storage_service_sdcard_get_free_bytes()` a cada linha gravada.
  - [ ] Desacoplar o upload automático em task FreeRTOS dedicada (`auto_upload_task` com trava de reentrância), para não bloquear a `logger_task` de gravar amostras durante toda a transmissão Wi-Fi/HTTPS.
- **Referências C6:** `components/business_logic/src/obd_logger.c` (`obd_logger_check_and_cleanup_space`, `obd_logger_decide_sd_cleanup`, `auto_upload_task`); commits `f530840`, `f4c5ef6`, `d90fd22`.

### UC-LOG-04 — Visualizador modal de arquivos do SD e utilitários de diagnóstico não bloqueantes
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `app_obd2` (visualizador SD reutilizável pelo `Sistema`)
- **Já existe:** Ações `"Listar Logs SD"`, `"Forçar Upload Drive"`, `"Testar Apps Script"` e `"Testar Despertar Android"` em `obd_settings_screen.c`.
- **Subitens faltantes:**
  - [ ] Abrir um popup modal rolável exibindo os nomes reais dos arquivos em `/sdcard` com botão `"Fechar"` (hoje `"Listar Logs SD"` mostra apenas a contagem `"Logs no SD: N arquivo(s)"` no rótulo de status).
  - [ ] Executar `"Testar Apps Script"` em task FreeRTOS assíncrona com feedback progressivo (`"Conectando ao Wi-Fi..."` -> `"Enviando arquivo de teste..."` -> resultado), eliminando o bloqueio da thread LVGL de até 20 s presente hoje em `test_script_cb()`.
  - [ ] Validar escrita real no Google Drive no `"Testar Apps Script"` via `POST` de um CSV de teste (`teste_conexao.csv`), em vez de apenas `GET`.
  - [ ] Reportar contagem de arquivos enviados no feedback de `"Forçar Upload Drive"` (`"Upload Concluido: N arquivo(s)"`) e diferenciar no `"Testar Despertar Android"` o envio direto via GATT conectado vs. fallback por advertising temporário (`CAR_ON:seq`).
- **Referências C6:** `components/ui/src/screens/test_screen.c`, `components/business_logic/src/obd_logger.c` (`obd_logger_test_upload`), `main/main.c` (`app_trigger_test_app_wake`); commits `65ea96e`, `bff3970`, `e5e5b5b`.

### UC-WIFI-01 — Coordenador SNTP com servidor secundário, pausa BLE e auto-upload pós-SNTP
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `Sistema` (`wifi_service`) e `app_obd2`
- **Já existe:** Fallback SNTP via Wi-Fi após espera sem sincronização BLE (`wifi_service_start_sntp_fallback`) com callbacks de notificação.
- **Subitens faltantes:**
  - [ ] Configurar servidor SNTP secundário (`time.google.com`) além de `pool.ntp.org`.
  - [ ] Pausar automaticamente o scan BLE durante a sessão Wi-Fi do `sntp_fallback_task()` (e retomar após liberar o rádio), como já ocorre no upload do `obd_logger`.
  - [ ] Reaproveitar a conexão Wi-Fi estabelecida no fallback SNTP para disparar o upload de logs pendentes antes de desligar o Wi-Fi (`on_upload_needed`).
- **Referências C6:** `components/services/wifi/src/wifi_service.c` (`wifi_sntp_task`, `wifi_service_connect_active`); commits `822354b`, `f4c5ef6`.

---

## 4. Conectividade Smartphone Android (BLE GATT `0xFF50`)

### UC-BLE-01 — Otimização de link BLE 2M PHY e metadados de precisão (`accuracy_m`) do GPS Android
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `Sistema` (`ble_service`, `phone_sync`)
- **Já existe:** Serviço GATT `0xFF50` (`0xFF51`..`0xFF54`), atualização de `conn_interval` (`7.5–15 ms`), cálculo Haversine de velocidade e wake `CAR_ON:seq`.
- **Subitens faltantes:**
  - [ ] Solicitar `BLE_GAP_LE_PHY_2M_MASK` (`ble_gap_set_prefered_le_phy`) ao conectar o smartphone para melhorar eficiência de rádio.
  - [ ] Aceitar payload GPS de 3 campos (`lat,lon,accuracy_m`) e armazenar/expor o valor de `accuracy_m` recebido nos formatos de 3 e 4 campos em `components/services/phone_sync/src/phone_sync.c`.
- **Referências C6:** `components/services/bluetooth/src/ble_service.c` (`BLE_GAP_EVENT_CONNECT`, `phone_sync_gps_write`); commits `9e6dd26`, `8cb79a6`, `f9ffa9c`.

---

## 5. Sistema, Energia, Telemetria e Usabilidade

### UC-SYS-01 — Proteção contra clique fantasma (ghost touch) ao acordar a tela apagada
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` (`main/main.c`)
- **O que falta implementar:**
  - [ ] Desabilitar o dispositivo touch do LVGL (`lv_indev_enable(touch_indev, false)`) sempre que o backlight apagar por inatividade (`SCREEN_SLEEP_NONE`), monitorar o toque físico bruto (`esp_lcd_touch_read_data`), acordar o display no toque e só reabilitar o `lv_indev` após o dedo ser solto — evitando acionamentos acidentais em botões com a tela apagada.
- **Referências C6:** `main/main.c` (`set_screen_power`, `screen_power_task`); commits `61dd599`, `6bca454`.

### UC-SYS-02 — Log de motivo de reset no boot e telemetria periódica de saúde (RAM/Heap/Stacks)
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` (`main/main.c`)
- **O que falta implementar:**
  - [ ] Registrar no boot o motivo do último reset via `esp_reset_reason()` com descrição legível (`POWERON`, `PANIC`, `TASK_WDT`, `BROWNOUT`, etc.).
  - [ ] Registrar periodicamente (ex.: a cada 60 s) `free_heap`, `min_free_heap`, `largest_free_block` e `uxTaskGetStackHighWaterMark()` das tasks críticas para diagnóstico de vazamentos e margem de stack (especialmente no ESP32-C6 sem PSRAM).
- **Referências C6:** `main/main.c` (`reset_reason_to_str`, `log_system_health_telemetry`); commits `eb97a89`, `6cb159e`, `81d6486`.

### UC-SYS-03 — Animação de scan Bluetooth na status bar, fuso horário e cache de consulta SD no System Info
- **Status:** `Parcialmente implementado`
- **Camada alvo:** `Sistema` (`ui_status_bar`, `system_info_screen`, `system_hal`)
- **Já existe:** Status bar unificada monocromática (GPS, SD, BT, Wi-Fi, bateria) e telemetria completa em `System Info`.
- **Subitens faltantes:**
  - [ ] Animar a opacidade do ícone Bluetooth (`LV_OPA_30 <-> LV_OPA_COVER`) enquanto `ble_service_is_scanning()` estiver ativo, distinguindo visualmente busca ativa de rádio apenas ligado/conectado.
  - [ ] Exibir o fuso horário (`TZ`) junto à hora em `System Info` (ex.: `14:32:05 (BRT3)`).
  - [ ] Cachear a consulta de espaço livre do SD (`f_getfree`) em intervalo mais espaçado (ex.: 30 s) em vez de consultar o barramento SD a cada 1 s enquanto `System Info` está aberto.
- **Referências C6:** `components/lvgl_ui/tileview/system_tile.c` (`bt_icon_opa_anim_cb`, `system_time_cb`, `s_sd_refresh_ticks`); commits `a73ce8d`, `33d4676`, `4a02119`, `6cb159e`.

---

## 6. Dependentes de Hardware Extra / Opcional (C6)

> Os casos abaixo existem no projeto C6 para uso com hardware adicional (**módulo GPS físico UART `ATGM336H`** e/ou **IMU `QMI8658`**). A placa **Waveshare ESP32-S3-Touch-LCD-1.47** não possui `QMI8658` nem `ATGM336H` integrados; na **ESP32-C6-Touch-LCD-1.47**, a IMU `QMI8658` está presente (atualmente usada apenas para auto-rotação) e o `ATGM336H` é um periférico UART externo opcional.

### UC-HW-01 — Módulo GPS físico UART (`ATGM336H` — NMEA + controle binário CASIC)
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` (`components/drivers/`, `components/services/gps/`)
- **Hardware exigido:** Módulo GPS externo `ATGM336H` via UART1
- **O que falta implementar:**
  - [ ] Driver UART com upgrade de baudrate (`9600 -> 115200`), parser NMEA (`$GNRMC`/`$GNGGA`), standby/wake em runtime (`gps_service_set_enabled`) e recuperação automática de UART silenciosa ou com baud corrompido.
  - [ ] Estratégia adaptativa de taxa (`1 Hz / 5 Hz / 10 Hz`) baseada em fix, HDOP e satélites, e fallback automático de constelação CASIC `$PCAS04` (`GPS+BDS` -> `GPS+BDS+GLONASS`).
- **Referências C6:** `components/services/gps/src/{gps_service.c,gps_parser.c,gps_strategy.c}`; commits `75b80e5`, `e5105c8`.

### UC-HW-02 — A-GNSS / Aiding de posição e horário UTC via CASIC `AID-INI` + NVS
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` (`components/services/gps/`, `storage_service`)
- **Hardware exigido:** Módulo GPS externo `ATGM336H`
- **O que falta implementar:**
  - [ ] Persistir e carregar última coordenada conhecida em NVS (`gps_location_storage`) e injetar pacotes binários CASIC `AID-INI` (posição + horário UTC obtido via BLE/SNTP) para acelerar o TTFF.
- **Referências C6:** `components/services/gps/src/gps_assist.c`, `components/services/storage_service/src/gps_location_storage.c`; commits `75b80e5`, `e5105c8`.

### UC-HW-03 — Fusão de velocidade GPS + IMU (`QMI8658` a 50 Hz) via Filtro de Kalman
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` / `app_obd2`
- **Hardware exigido:** IMU `QMI8658` (presente no C6, ausente no S3)
- **O que falta implementar:**
  - [ ] Leitura de acelerômetro + giroscópio do `QMI8658` a 50 Hz alimentando Filtro de Kalman de 2 estados (`[speed_mps, accel_bias_mps2]`) com compensação de gravidade e auto-calibração do eixo longitudinal do veículo para interpolar velocidade entre pacotes GPS.
- **Referências C6:** `components/business_logic/src/speed_fusion.c`, `components/esp_bsp/bsp_qmi8658.c`, `main/main.c` (`imu_speed_task`); commits `75b80e5`, `e5105c8`.

### UC-HW-04 — Arbitragem inteligente multi-fonte de velocidade (`speed_source`)
- **Status:** `Não implementado`
- **Camada alvo:** `Sistema` / `app_obd2`
- **Hardware exigido:** Módulo GPS `ATGM336H` + IMU `QMI8658` (em paralelo ao GPS do smartphone)
- **O que falta implementar:**
  - [ ] Comparar continuamente o erro estimado em metros (HDOP, satélites, `accuracy_m` e idade da amostra) entre GPS físico e GPS do celular com histerese anti-oscilação (`1.0 m` / razão `0.85`), mantendo modo `phone_only_direct_mode` quando o módulo físico estiver desabilitado.
- **Referências C6:** `components/business_logic/src/speed_source.c`; commits `8cb79a6`, `d67b967`.

### UC-HW-05 — Opção `"GPS Sempre Ligado"` em diagnóstico/configurações
- **Status:** `Não implementado`
- **Camada alvo:** `app_obd2` / `Sistema`
- **Hardware exigido:** Módulo GPS `ATGM336H`
- **O que falta implementar:**
  - [ ] Toggle para manter o módulo GPS físico ligado mesmo com o carro desligado (`CAR_STATE_OFF`) para testes de recepção e TTFF em bancada.
- **Referências C6:** `components/ui/src/screens/test_screen.c` (ação 9), `main/main.c` (`app_set_gps_force_on`); commit `e5105c8`.
