---
name: testing-validation
description: >-
  Define estrategia, criacao, execucao e auditoria de testes unitarios (Unity/ESP-IDF em unity-app), testes de fronteira (edge cases e limites) e testes automatizados no simulador de PC (pc_simulator --smoke-test), com regras obrigatorias de validacao e verificacao de aderencia a demanda real. Use sempre que criar, alterar ou revisar testes, validar novos apps, features ou correcoes de bugs, ou executar o simulador em modo automatizado.
---

# Testes Unitários, de Fronteira e Simulador de PC

Esta skill define o padrão obrigatório de qualidade e validação para o sistema **ESP32-S3-Touch-LCD-1.47**. Todo teste deve provar que o **comportamento real pedido** funciona — inclusive nas bordas — e não apenas compilar ou passar em um "happy path".

Para a matriz completa de casos de fronteira por domínio, catálogo de anti-padrões ("testes de fachada"), templates em C e checklist de auditoria, consulte [Matriz de Fronteira, Anti-Padrões e Templates](./references/boundary-and-demand-checklist.md).

---

## 1. Pirâmide de Testes do Projeto

| Camada | Onde vive | O que valida | Comando de execução |
| :--- | :--- | :--- | :--- |
| **1. Unitários (Unity)** | `components/<camada>/<comp>/test/test_*.c` e `apps/<app_id>/test/test_*.c` | Contratos de módulos, máquinas de estado, injeção de mocks (`*_set_ops`, `system_hal_set_provider`), isolamento de recursos | `cd unity-app; . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build` |
| **2. Fronteira (Boundary)** | Nos mesmos `test_*.c` da camada unitária (e asserções extremas no simulador) | `NULL`, vazios, `min-1`/`min`/`max`/`max+1`, wraparound `uint32_t`, capacidade `N`/`N+1`, bordas de gatilho, refcount sob/sobre fluxo | Executados junto com a suíte Unity (`unity_run_all_tests()`) e/ou `--smoke-test` |
| **3. Automatizado E2E (Simulador PC)** | `pc_simulator/src/main.c` (`run_smoke_test`) | Fluxos completos LVGL 9.6 (`320×172`), navegação horizontal, sub-telas, Exit App sem pausar, aquisição/liberação de BLE/Wi-Fi na UI, gatilhos e atalhos | `.\pc_simulator\run.ps1 -Rebuild -SmokeTest` |

---

## 2. Regras para Testes Unitários (Unity / ESP-IDF)

1. **Registro obrigatório**: todo componente ou app com testes deve ter `test/CMakeLists.txt` com `REQUIRES unity <nome>` e constar em `TEST_COMPONENTS` dentro de [unity-app/CMakeLists.txt](../../../unity-app/CMakeLists.txt).
2. **Desacoplamento de hardware**: teste lógica de produção via injeção de dependência já existente no projeto (`ble_service_set_ops()`, `wifi_service_set_ops()`, `system_hal_set_provider()`, callbacks de `app_desc_t` e `app_trigger_t`) — nunca dependa de periféricos reais em testes unitários.
3. **Isolamento total entre `TEST_CASE`**:
   - Zere contadores/flags estáticos no início de cada `TEST_CASE`.
   - Reinicialize o módulo (`app_manager_init(NULL)` ou `app_manager_reset()`) antes das asserções.
   - Restaure `*_set_ops(NULL)` e `system_hal_set_provider(NULL)` ao final do teste para não vazar mocks para os testes seguintes.
4. **Invariantes críticos do sistema**:
   - Apenas **1 aplicativo** ativo por vez; `on_stop()` do anterior roda antes de `on_start()` do próximo.
   - `app_example` e todo novo app alocam contexto em `on_start()` e liberam/zeram tudo em `on_stop()`.
   - Rádios (`ble_service`, `wifi_service`) mantêm `refcount == 0` fora de uso e só inicializam/desinicializam nas transições `0 -> 1` e `1 -> 0`.

---

## 3. Regras para Testes de Fronteira (Obrigatórios)

Toda alteração lógica, validação, parser, contador, timer ou máquina de estado **deve** cobrir as categorias aplicáveis:

1. **Nulos e vazios**: ponteiros `NULL` (saída, config, ops, `app_id`), strings vazias ou IDs inexistentes.
2. **Limites numéricos e clamp**: `min - 1`, `min`, valor nominal, `max`, `max + 1` e valores negativos quando o parâmetro é `int`.
3. **Wraparound e tempo**: overflow de `uint32_t` em cálculos de timeout (`now_ms - last_activity_ms`), `dt_ms == 0` e `dt_ms` elevado.
4. **Capacidade e saturação**: inserir `N` itens (sucesso) e `N + 1` (rejeição limpa sem corrupção de memória), ex.: `APP_MAX_COUNT` (12), `APP_MAX_TRIGGERS` (8), `MAX_SUB_DEPTH` (4), `BLE_SERVICE_MAX_DEVICES` (24).
5. **Transições de estado e idempotência**:
   - Chamar `release()` ou `stop()` quando já está em `0` / parado.
   - Chamar operações (`start_scan`, `connect`) antes de `acquire()`.
   - Gatilho (`app_trigger_t`) permanecendo `true` em múltiplos polls não pode reiniciar o app (somente borda de subida).
   - Falhas injetadas (`init_stack` ou `on_start` retornando `false`) não devem deixar `refcount` ou estado ativo corrompidos.
6. **Limiares geométricos e de UI**: `SWIPE_MIN_DX - 1` vs `SWIPE_MIN_DX`, razão diagonal `(adx * 10) < (ady * 13)`, colunas extremas `0` e `total_cols - 1`.

Consulte a tabela completa em [references/boundary-and-demand-checklist.md](./references/boundary-and-demand-checklist.md).

---

## 4. Regras para Testes Automatizados no Simulador de PC (`pc_simulator/`)

1. **Quando atualizar o simulador**:
   - Novo app em `apps/<app_id>/`: adicionar fontes/includes em [pc_simulator/CMakeLists.txt](../../../pc_simulator/CMakeLists.txt), registrar em [pc_simulator/src/main.c](../../../pc_simulator/src/main.c) e adicionar cenário em `run_smoke_test()`.
   - Nova tela, sub-tela, fluxo de navegação, gatilho, rotação ou uso de rádio na UI: adicionar etapa automatizada em `run_smoke_test()`.
2. **Determinismo sem interação humana**:
   - Dirija o teste exclusivamente por APIs determinísticas (`shell_ui_goto_col`, `shell_ui_navigate_swipe`, `shell_ui_push_subscreen`, `shell_ui_open_app`, `shell_ui_handle_home_button`, `app_manager_tick`, `pc_mocks_*`) intercaladas com `run_frames(n)`.
   - Não dependa de posição de mouse, foco de janela ou digitação manual no `--smoke-test`.
3. **Contrato estrito de saída**:
   - Cada verificação que falhar deve imprimir `FAIL: <motivo objetivo>\n` em `stderr` e retornar código diferente de `0`.
   - Apenas quando **todas** as asserções passarem, imprimir `SMOKE_TEST_OK\n` em `stdout` e retornar `0`.
   - Mantenha a compilação limpa sob `-Wall -Wextra` (`PC_SIMULATOR=1`).
4. **Limites conhecidos do simulador (`pc_mocks.c`)**:
   - [pc_simulator/src/pc_mocks.c](../../../pc_simulator/src/pc_mocks.c) faz stub no-op de `xTaskCreate`, `vTaskDelete`, `vTaskDelay`, além de mockar `system_hal`, NVS/SD e pilhas BLE/Wi-Fi.
   - Portanto, o simulador **prova**: renderização/layout LVGL 9.6 (`320×172`), navegação, sub-telas, Exit App sem pausar, ciclo de vida síncrono, `refcount` disparado pela UI e persistência simulada.
   - O simulador **não prova**: concorrência real de tasks FreeRTOS, deadlock de mutex (`lvgl_port_lock`), timing de I2C/SPI/LCD JD9853/Touch AXS5106L, montagem SDMMC 4-bit, consumo real, ADC de bateria ou rádio BLE/Wi-Fi físico.

---

## 5. Verificação de Aderência à Demanda Real (Anti-Teste-de-Fachada)

Antes de considerar um teste válido, aplique esta verificação em 4 passos:

1. **Rastreabilidade Demanda → Teste**: liste cada requisito ou critério de aceite da solicitação do usuário (ou bug reportado) e aponte exatamente qual `TEST_CASE` ou etapa do `--smoke-test` valida aquele comportamento. Se um requisito não tiver asserção correspondente, a cobertura está incompleta.
2. **Prova de Falha Real (Red → Green / Mutação Mental ou Real)**:
   - Para **bugs**: o teste deve reproduzir o cenário exato da falha (comportamento incorreto sem o fix, verde com o fix).
   - Para **novas features/regras**: pergunte *"se eu inverter um `<` para `<=`, remover um `*_release()` ou pular uma validação, qual asserção quebra?"*. Se nenhuma quebrar, o teste é insuficiente.
3. **Proibições Anti-Fachada**:
   - Não testar o mock em vez do código real de produção.
   - Não escrever testes que apenas checam "não crashou" sem verificar pós-condições de estado/retorno.
   - Não cobrir apenas o caminho feliz ignorando entradas inválidas, limites e caminhos de erro.
   - Nunca enfraquecer, comentar ou remover asserções apenas para fazer a suíte passar.
   - Nunca afirmar que hardware físico foi validado com base apenas no `SMOKE_TEST_OK` do PC.
4. **Declaração de Cobertura na Entrega**: ao concluir uma tarefa com testes, informe de forma concisa:
   - O que está **comprovado** (requisitos atendidos + fronteiras verificadas).
   - O que foi **executado** (comandos e resultado real: `SMOKE_TEST_OK`, warnings, builds).
   - O que **depende de validação no ESP32-S3 físico** (se houver).

---

## 6. Comandos de Execução e Quality Gate

Execute em **PowerShell 5.1** (sem `&&` / `||`, use `;`):

```powershell
# 1. Build do firmware principal (zero warnings)
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build

# 2. Build da suíte Unity (zero warnings)
Push-Location unity-app; . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build; Pop-Location

# 3. Build e teste automatizado no simulador de PC (exit code 0 + SMOKE_TEST_OK)
.\pc_simulator\run.ps1 -Rebuild -SmokeTest
```

Quando a placa **ESP32-S3** estiver conectada, execute também na pasta `unity-app`:

```powershell
Push-Location unity-app; . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py flash monitor; Pop-Location
```

**Critério de aprovação (Quality Gate)**:
- Build principal + `unity-app` concluem com código `0` e **zero warnings** nos arquivos do repositório.
- `.\pc_simulator\run.ps1 -Rebuild -SmokeTest` compila com **zero warnings**, imprime `SMOKE_TEST_OK` e sai com código `0`.
- Cada requisito da demanda real está coberto por asserção verificável (unitária + fronteira + E2E no simulador quando tocar UI/fluxo).
- Lacunas dependentes de hardware físico foram explicitamente reportadas.
