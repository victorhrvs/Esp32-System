---
name: app-management
description: >-
  Gerencia o ciclo de vida, registro, isolamento de RAM/PSRAM, telas, configuracoes proprias, gatilhos automaticos (app_trigger_t) e integracao no simulador PC de aplicativos em apps/<app_id>/ para o sistema ESP32-S3 Touch LCD 1.47". Use sempre que criar, editar, remover ou depurar um aplicativo.
---

# Gerenciamento de Aplicativos (`apps/<app_id>/`)

Apenas **1 aplicativo** fica ativo por vez. Quando fechado, um aplicativo não deve manter tasks, timers LVGL, handles de rádio (`BLE`/`Wi-Fi`) ou buffers grandes alocados.

---

## 1. Estrutura Obrigatória de um Aplicativo

```text
apps/<app_id>/
├── CMakeLists.txt
├── include/
│   └── <app_id>.h          # Expõe const app_desc_t *<app_id>_get_desc(void);
├── src/
│   └── <app_id>.c          # Implementação isolada (contexto dinâmico no heap)
└── test/
    ├── CMakeLists.txt
    └── test_<app_id>.c     # Testes Unity do app
```

---

## 2. Contrato `app_desc_t`

Definido em `components/core/include/app_manager.h`:

| Campo | Descrição |
| :--- | :--- |
| `id` | Identificador único curto (ex.: `"app_example"`) |
| `name` | Nome exibido no card do Launcher e em `"Config. <App>"` |
| `icon_symbol` | Símbolo LVGL (ex.: `LV_SYMBOL_CHARGE`) |
| `accent_color_hex` | Cor de destaque do card (ex.: `0x00A859`) |
| `page_count` | Número de páginas horizontais (`1..APP_MAX_PAGES`) |
| `on_start(api)` | Aloca contexto, adquire serviços (`ble_service_acquire`/`wifi_service_acquire` se precisar), cria tasks/timers |
| `on_stop()` | Libera **todos** os recursos, timers, tasks e chama `*_release()` nos serviços adquiridos |
| `on_create_page(page_idx, parent)` | Cria os widgets da página `page_idx` dentro de `parent` |
| `on_destroy_page(page_idx)` | Limpa referências/timers exclusivos daquela página (opcional) |
| `on_open_settings(parent)` | Cria sub-tela de configurações do app (opcional; se `NULL`, item não aparece no System Info) |
| `on_close_settings()` | Limpa referências da sub-tela de configurações (opcional) |
| `wants_keep_screen_on()` | Retorna `true` para inibir apagamento automático por inatividade |
| `on_periodic_tick(dt_ms)` | Callback opcional para apps sem task dedicada |

---

## 3. Regras de Memória e Execução

1. **Zero custo fechado**: não declare arrays globais grandes nem timers estáticos. Aloque uma struct de contexto (`<app>_ctx_t`) em `on_start()` e zere/libere em `on_stop()`.
2. **Exit App não pausa o app**: quando o usuário desliza da Página 1 para a tela de aviso de saída (`Col 0`), o app **continua rodando**. Só `on_stop()` é chamado quando o usuário confirma a saída (tocando na tela de saída, em `"Voltar ao Launcher"` ou no botão `BOOT`).
3. **Serviços sob demanda**: se o app usar BLE ou Wi-Fi, chame `ble_service_acquire()` / `wifi_service_acquire()` em `on_start()` e obrigatoriamente `*_release()` em `on_stop()`.
4. **Concorrência**: o `app_manager` garante transição atômica e loga RAM interna + PSRAM livre antes e depois de `on_start()` e `on_stop()`.

---

## 4. Gatilhos Automáticos (`app_trigger_t`)

O `app_manager` suporta até 8 gatilhos desacoplados (`app_trigger_t`):
- `name`: nome do gatilho para log.
- `app_id`: aplicativo alvo.
- `should_activate(void *ctx)`: retorna `true` quando o evento externo (ex.: divisor resistivo no ADC, GPIO, botão) pedir abertura do app.
- `auto_switch`: se `true`, abre automaticamente o app quando `should_activate` transitar de `false` para `true`.
- O `screen_power_task` avalia os gatilhos via `app_manager_poll_triggers()`.

---

## 5. Checklist para Adicionar um Novo App

1. Criar `apps/<app_id>/` com `CMakeLists.txt`, `include/`, `src/` e `test/`.
2. Registrar no `main/main.c` com `app_manager_register(<app_id>_get_desc())` e adicionar `<app_id>` em `PRIV_REQUIRES` de `main/CMakeLists.txt`.
3. Adicionar `<app_id>` em `TEST_COMPONENTS` de `unity-app/CMakeLists.txt`.
4. Adicionar `apps/<app_id>/src/<app_id>.c` e seu `include/` no `pc_simulator/CMakeLists.txt` e registrar em `pc_simulator/src/main.c`.
5. Validar `idf.py build` (raiz + `unity-app`) e `.\pc_simulator\run.ps1 -Rebuild -SmokeTest`.
