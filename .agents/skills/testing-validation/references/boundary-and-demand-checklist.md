# Matriz de Fronteira, Anti-Padrões e Templates de Teste

Referência complementar à skill [testing-validation](../SKILL.md) com casos concretos do repositório **ESP32-S3-Touch-LCD-1.47**.

---

## 1. Matriz de Casos de Fronteira por Domínio

| Módulo / Domínio | Constantes / Regras Reais | Casos de Fronteira Obrigatórios |
| :--- | :--- | :--- |
| **`app_manager`** (`components/core/include/app_manager.h`) | `APP_MAX_COUNT = 12`, `APP_MAX_TRIGGERS = 8`, `APP_MAX_PAGES = 6` | - `register(NULL)`, `id == NULL`, ID duplicado<br>- Registrar `APP_MAX_COUNT` apps (OK) e `APP_MAX_COUNT + 1` (rejeitado)<br>- `launch(NULL)` / `launch("inexistente")` sem derrubar app ativo<br>- `on_start()` retornando `false` não deixa app ativo nem trava próximo launch<br>- Troca direta `app_a -> app_b` garante `a.on_stop()` antes de `b.on_start()`<br>- `stop_active()` repetido quando já não há app ativo (idempotente / `false`)<br>- Gatilho: `APP_MAX_TRIGGERS` + 1 rejeitado; borda de subida (`false -> true` lança; `true -> true` não reinicia; `true -> false -> true` relança); `auto_switch = false` não força troca<br>- `app_manager_tick(0)` e `app_manager_tick(UINT32_MAX)` quando não há app ativo |
| **`screen_power`** (`components/core/include/screen_power.h`) | `SCREEN_POWER_DEFAULT_TIMEOUT_MS = 30000U` | - `now - last == timeout - 1` (mantém ligado)<br>- `now - last == timeout` (desliga)<br>- `now - last > timeout` com `keep_screen_on = true` (mantém ligado mesmo com `is_currently_on = false`)<br>- Wraparound `uint32_t`: `last = 0xFFFFF000U`, `now` antes e depois do timeout<br>- `timeout == 0` |
| **`shell_ui`** (`components/core/src/shell_ui.c`) | `SWIPE_MIN_DX = 36`, `(adx * 10) < (ady * 13)`, `MAX_SUB_DEPTH = 4` | - Swipe exatamente em `dx = 35` (`NONE`) vs `dx = 36` (`LEFT`/`RIGHT`)<br>- Swipe exatamente na fronteira de inclinação `adx * 10 == ady * 13` (aceita) vs `adx * 10 < ady * 13` (rejeita)<br>- Swipe vertical puro e toque parado (`dx = 0, dy = 0`)<br>- `goto_col(-1)` e `goto_col(total_cols + 10)` fazem clamp seguro em `0..total_cols-1`<br>- Empilhar `MAX_SUB_DEPTH + 1` sub-telas não estoura array; `pop_subscreen()` com pilha vazia é seguro<br>- `Exit App` (`Col 0`) mantém o app rodando e preservando estado; swipe esquerdo retorna para `Col 1` sem resetar<br>- `Home` em sub-tela profunda fecha sub-telas, para o app ativo e volta ao Launcher `Col 0` |
| **`storage_service` / `system_config_storage`** | Rotação válida: `90` ou `270`; brilho: `1..100` | - Rotação: `0`, `89`, `90`, `91`, `180`, `270`, `360`, `UINT16_MAX`<br>- Brilho: `-50`, `0`, `1`, `50`, `100`, `101`, `255`, `INT_MAX`, `INT_MIN`<br>- `load_*()` retorna valor padrão quando chave ainda não foi gravada<br>- Round-trip completo `save(v)` → `load(outro_default) == v` |
| **`bluetooth` / `wifi`** | `BLE_SERVICE_MAX_DEVICES = 24`, refcount sob demanda | - Operação antes de `acquire()` (`start_scan`, `connect`) retorna `false`<br>- `acquire()` repetido (`0 -> 1 -> 2`): `init_stack` chamado apenas **1 vez**<br>- `release()` parcial (`2 -> 1`): serviço segue ativo, `deinit_stack` **0 vezes**<br>- `release()` final (`1 -> 0`): `deinit_stack` chamado **1 vez**, `is_active() == false`<br>- `release()` extra em `refcount == 0`: **nunca** fica negativo nem chama `deinit_stack` de novo<br>- `init_stack` retornando `false`: `refcount` permanece `0`, `is_active() == false`<br>- `get_discovered_devices(NULL, N)` ou `max_devices <= 0` sem crash |
| **`system_hal`** (`components/drivers/system_hal/include/system_hal.h`) | `chip_name[24]`, campos opcionais `has_temp`, `has_battery`, `sd_mounted` | - `system_hal_get_info(NULL)` retorna `false`<br>- Provider customizado retornando `false`<br>- Campos opcionais `has_temp = false`, `has_battery = false`, `sd_mounted = false` tratados pela UI sem lixo ou divisão por zero<br>- Restaurar `system_hal_set_provider(NULL)` após o teste |
| **`apps/<app_id>`** | Contrato `app_desc_t` | - `get_desc()` não nulo, `id`/`name` válidos, `page_count` em `1..APP_MAX_PAGES`<br>- Antes de `on_start()`: `is_running() == false`, getters retornam estado neutro<br>- Ciclo completo `launch -> tick(0) -> tick(dt) -> stop`: estado avança e volta a zero no `stop`<br>- Reabertura consecutiva (`launch -> tick -> stop -> launch`): não herda contador/estado antigo<br>- `on_create_page(page_idx, parent)` para cada página `0..page_count-1` sem vazar timers/objetos no `on_stop()` |

---

## 2. Catálogo de Anti-Padrões (Testes de Fachada vs. Teste Real)

| Anti-Padrão (NÃO aceito) | Por que falha em atender à demanda real | Como escrever corretamente |
| :--- | :--- | :--- |
| **Testar o mock em vez do módulo** | Chama o callback fake diretamente e verifica que ele retornou `true` | Injeta o mock via `*_set_ops()` / `system_hal_set_provider()`, chama a **API real** do módulo e verifica efeitos colaterais e contadores de chamada do contrato |
| **Só "happy path"** | Não garante segurança contra `NULL`, estouro de fila, wraparound ou `release()` extra | Inclui casos `min-1`, `min`, `max`, `max+1`, `NULL` e transições inválidas na mesma suíte |
| **Teste "não crashou"** | Executa uma função sem nenhuma asserção de pós-condição | Verifica estado resultante (`app_manager_get_active()`, `ble_service_get_refcount()`, `shell_ui_get_current_col()`, `shell_ui_get_top_subscreen()`, valores retornados) |
| **Estado vazado entre `TEST_CASE`** | Um teste só passa porque outro rodou antes (ou falha isolado) | Reseta variáveis estáticas e chama `app_manager_init(NULL)` no início; restaura `*_set_ops(NULL)` no final |
| **Enfraquecer asserção para ficar verde** | Esconde bug real de produção (ex.: trocar `== 1` por `>= 0`) | Mantém a asserção fiel à regra de negócio e corrige o código de produção (ou revisa o requisito com o usuário) |
| **Smoke test manual/frágil** | Depende de clicar em janela ou `Sleep` aleatório | Usa APIs determinísticas + `run_frames(n)` com `FAIL: ...` em `stderr` e retorno `!= 0` em qualquer divergência |
| **Falsa sensação de cobertura de hardware** | Assume que `SMOKE_TEST_OK` prova DMA, I2C, SDMMC 4-bit ou BLE real | Declara explicitamente o que `pc_mocks.c` simulou e lista o que ainda precisa de validação no ESP32-S3 físico |

---

## 3. Templates Prontos em C

### 3.1. `test/CMakeLists.txt` de um componente ou app

```cmake
idf_component_register(
    SRCS
        "test_<modulo>.c"
    INCLUDE_DIRS "."
    REQUIRES unity <nome_do_componente_ou_app>
)
```

> Lembre-se de incluir `<nome_do_componente_ou_app>` em `TEST_COMPONENTS` no arquivo `unity-app/CMakeLists.txt`.

### 3.2. `test_<modulo>.c` (Unitário + Fronteira + Isolamento)

```c
#include "unity.h"
#include "<modulo>.h"

/* Estado local de mock - sempre zerado no inicio de cada TEST_CASE */
static int s_mock_calls = 0;

static void reset_test_state(void)
{
    s_mock_calls = 0;
}

TEST_CASE("<modulo> atende requisito nominal", "[<tag>]")
{
    reset_test_state();
    /* 1. Arrange: configurar mocks via *_set_ops() / provider */
    /* 2. Act: chamar a API real do modulo */
    /* 3. Assert: verificar retorno + estado interno + chamadas de contrato */
    /* 4. Cleanup: restaurar *_set_ops(NULL) se aplicavel */
}

TEST_CASE("<modulo> rejeita entradas de fronteira e falhas", "[<tag>]")
{
    reset_test_state();
    /* Testar NULL, min-1, min, max, max+1, capacidade N/N+1, release/stop extra */
}
```

### 3.3. Etapa determinística em `pc_simulator/src/main.c` (`run_smoke_test`)

```c
/* N. <Descricao do requisito real validado na UI> */
if (!shell_ui_open_app("app_meu_app")) {
    fprintf(stderr, "FAIL: failed opening app_meu_app\n");
    return 1;
}
run_frames(4);

if (shell_ui_get_current_col() != 1) {
    fprintf(stderr, "FAIL: app_meu_app should open on col 1\n");
    return 1;
}

/* Avancar estado / exercitar navegacao e verificar pos-condicao */
app_manager_tick(1000);
run_frames(2);
/* if (<condicao_real_falhou>) { fprintf(stderr, "FAIL: ...\n"); return 1; } */

/* Sempre limpar voltando ao Launcher e conferindo liberacao */
shell_ui_handle_home_button();
run_frames(4);
if (shell_ui_get_current_col() != 0) {
    fprintf(stderr, "FAIL: home should return to Launcher col 0\n");
    return 1;
}
```

---

## 4. Checklist de Auditoria (Demanda Real)

Use antes de finalizar qualquer tarefa que crie ou altere testes:

- [ ] **Rastreabilidade**: cada requisito/bug pedido pelo usuário tem ao menos uma asserção explícita ligada a ele?
- [ ] **Falha comprovada**: se a lógica principal ou a correção do bug fosse desfeita, pelo menos um teste falharia com mensagem clara?
- [ ] **Fronteiras cobertas**: `NULL`, vazio, `min-1`/`min`/`max`/`max+1`, saturação `N`/`N+1`, wraparound e chamadas fora de ordem aplicáveis foram testados?
- [ ] **Isolamento**: cada `TEST_CASE` limpa estado antes e restaura mocks (`NULL`) depois?
- [ ] **Simulador E2E**: se a mudança afeta UI, app, navegação, sub-tela, gatilho ou rádio na interface, `run_smoke_test()` foi atualizado e passou com `SMOKE_TEST_OK`?
- [ ] **Zero warnings**: firmware principal, `unity-app` e `pc_simulator` compilam sem warnings nos arquivos do projeto?
- [ ] **Transparência de hardware**: o relatório final distingue claramente o que foi provado no PC/Unity daquilo que exige validação física no ESP32-S3?
