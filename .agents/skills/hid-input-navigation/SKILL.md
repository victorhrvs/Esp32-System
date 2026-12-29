---
name: hid-input-navigation
description: >-
  Define regras de navegacao multi-entrada (touch, teclado, mouse e joystick/gamepad) e compatibilidade de aplicativos com dispositivos HID (BLE HOGP e simulador PC) no sistema ESP32-S3 Touch LCD 1.47 (320x172). Use sempre que criar, editar ou revisar telas, popups, listas, sliders ou aplicativos para garantir suporte consistente a HID.
---

# Navegação Multi-Entrada e Compatibilidade HID

Esta skill define o contrato obrigatório para que toda interface do sistema e todo aplicativo em `apps/<app_id>/` funcionem de forma consistente com **touch**, **teclado**, **mouse** e **joystick/gamepad** — tanto via **BLE HID Host (NimBLE HOGP)** no ESP32-S3 quanto via teclado/joystick nativo no `pc_simulator`.

Para tabelas completas de mapeamento, API `hid_event_t` / `on_hid_event`, exemplo de aplicativo compatível e checklist de testes, consulte [Mapeamento HID e Guia de Apps](./references/hid-mapping-and-app-guide.md).

---

## 1. Modelo Unificado de Ações (`hid_action_t`)

O shell traduz eventos de teclado, joystick e mouse em ações lógicas desacopladas (`components/core/include/hid_input.h`):

| Ação | Teclado | Joystick / Gamepad | Comportamento |
| :--- | :--- | :--- | :--- |
| `UP` / `DOWN` | `↑` / `↓` | D-pad / Analógico esq. | Move foco vertical (ou rola lista) |
| `LEFT` / `RIGHT` | `←` / `→` | D-pad / Analógico esq. | Move foco horizontal; na borda, troca página; em slider em edição, ajusta `±5%` |
| `ENTER` | `Enter` / `Space` | **Botão inferior** (A / Cruz) | Ativa item, abre app, entra/sai da edição de slider, **confirma saída** no diálogo `"Sair de <App>?"` |
| `BACK` | `Esc` | **Botão esquerdo** (X / Quadrado) | Fecha popup/edição, volta 1 sub-tela, volta 1 página à esquerda, ou abre/cancela `"Sair de <App>?"` |
| `PAGE_PREV` / `PAGE_NEXT` | `PageUp` / `PageDown` | `LB` / `RB` (`L1`/`R1`) | Avança ou recua 1 página horizontal diretamente |
| `HOME` | `H` | `Start` / `Guide` | Retorna ao Launcher (ou fecha popup de confirmação se aberto) |
| `ACTION_A` / `ACTION_B` | *(livre)* | **Botão direito** (B/O) / **Botão superior** (Y/△) | Reservados para uso livre dentro do aplicativo ativo |

---

## 2. Foco Adaptativo e Ordem Visual (Sem Poluir o Touch)

1. **Indicador visual sob demanda**: o contorno de foco só aparece quando o usuário utiliza **teclado** ou **joystick**.
   - Item clicável: borda `2 px` azul/ciano (`RGB(0, 140, 255)`).
   - Item de lista não clicável (`ui_flex_list`, somente-leitura): borda `2 px` cinza-azulada sutil (`RGB(115, 130, 160)`); **`ENTER` é no-op silencioso**.
   - Slider em modo de edição: borda `2 px` âmbar (`RGB(255, 160, 0)`).
2. **Ordem visual rigorosa (topo → base, esquerda → direita)**:
   - O **1º item** é sempre o mais superior na tela (ex.: `Configurações` no `System Info`; primeiro item útil nas sub-telas, pois não há mais botão `< Voltar`) e o **último item** é o mais inferior (ex.: slider de brilho no `System Info`).
   - Containers roláveis (`ui_flex_list`) são agrupados como um bloco pela posição na tela para que itens rolados fora da viewport não se misturem com controles fixos abaixo, com auto-scroll imediato (`LV_ANIM_OFF`) ao navegar.
   - `UP`/`DOWN` percorrem item a item / linha a linha; `LEFT`/`RIGHT` movem dentro da mesma faixa horizontal e trocam de página nas bordas.
   - **Sem wraparound** nos extremos. Ao entrar na tela sem foco, `DOWN` seleciona o **1º item (topo)** e `UP` seleciona o **último item (base)**.
3. **Ocultação no touch**: qualquer toque na tela (ou clique de mouse) oculta imediatamente o contorno de foco de teclado/joystick.
4. **Sem bloquear swipe**: widgets focáveis continuam compatíveis com o `shell_swipe_tracker_t` (swipe iniciado sobre botão cancela o clique e desliza a página).

---

## 3. Regra Obrigatória do Botão `BACK` (`hid_resolve_back_action`)

O comportamento de `BACK` (`Esc` ou botão esquerdo do joystick) segue uma hierarquia determinística:

1. **Passkey popup / alerta modal** ou **slider em modo edição** → fecha o modal / sai da edição sem navegar.
2. **Sub-tela empilhada** (ex.: `Configurações`, `Bluetooth`, `OTA`, `Config. <App>`) → desempilha **1 nível**.
3. **Tela `System Info` ou página `2..N` do app** → volta **1 página para a esquerda** até chegar na Página 1 do app.
4. **Página 1 do app** → exibe a tela de confirmação `"Sair de <App>?"` (`Col 0`). **O app continua rodando em segundo plano.**
5. **Tela `"Sair de <App>?"` (`Col 0`)**:
   - Pressionar **`BACK` novamente** → retorna para o app (Página 1), sem pausá-lo.
   - Pressionar **`ENTER`** → fecha o app (`on_stop()`) e volta ao Launcher.
6. **Bloqueio OTA**: enquanto uma transferência OTA estiver ativa (`busy`), `BACK` não pode interromper ou fechar a tela.

---

## 4. Modo de Edição Explícito para Sliders

Para evitar ajustes acidentais ao navegar por listas (como o brilho no `System Info`):

1. Foco no slider → `←` / `→` **continuam navegando** normalmente.
2. `ENTER` (ou botão inferior) → entra em **modo edição** (borda âmbar `2 px`).
3. Em modo edição → `←` / `→` ajustam o valor em passos de **±5%** (respeitando `min`/`max`).
4. `ENTER` ou `BACK` → encerra o modo edição e devolve o slider à navegação normal.

---

## 5. Cursor de Mouse BLE

- Criado em `lv_layer_sys()` apenas sob demanda (aparece ao conectar ou mover o mouse, desaparece ao desconectar).
- Suporta **clique**, **arraste horizontal** (integrado ao `shell_swipe_tracker_t`) e **scroll vertical pela roda** (`wheel`).

---

## 6. Regras de Desenvolvimento para Aplicativos (`apps/<app_id>/`)

1. **Contrato híbrido**:
   - Controles padrão LVGL (`lv_button`, `ui_flex_list`, `lv_switch`, `lv_slider`) recebem foco e ativação automáticos pelo shell — não reimplemente navegação básica.
   - Se o app precisar capturar ações extras (`ACTION_A`, `ACTION_B`, teclas direcionais customizadas ou controle analógico contínuo), implemente o callback opcional `bool (*on_hid_event)(const hid_event_t *ev)` em `app_desc_t`.
2. **Retorno de consumo**: retorne `true` se o app tratou o evento; retorne `false` para que o shell execute o comportamento padrão (`BACK`, `PAGE_PREV/NEXT`, foco).
3. **Nunca engula `BACK` sem justificativa**: só consuma `HID_ACTION_BACK` se o app tiver um estado interno/sub-painel próprio para fechar antes da saída. Na tela principal do app, deixe o shell abrir `"Sair de <App>?"`.
   - **Switch em linha inteira**: use `ui_flex_list_add_switch()` (ou `ui_flex_list_bind_switch_row()`) para que toque em qualquer ponto da linha ou `ENTER` alternem o switch sem foco duplicado.
   - **Confirmação de exclusão**: toda ação destrutiva deve chamar `shell_ui_show_confirm()` (ícone `LV_SYMBOL_TRASH`, foco inicial em `Cancelar`, `BACK` cancela com segurança).
   - **BLE sob demanda**: apps **não** devem chamar `ble_service_acquire()` apenas para ler teclado/mouse/joystick — o shell e o serviço BLE gerenciam conexões HID globalmente (com limite de **2 conexões simultâneas** e toggle `"Auto-reconectar HID"` em `Configurações`).
5. **Compatibilidade de layout 320×172**: preserve `>= 2 px` de respiro visual ao redor de botões, itens de lista e sliders para que a borda de foco não seja cortada por `overflow`.
6. **Limpeza no `on_stop()`**: nenhum foco, timer ou ponteiro para widget destruído deve sobreviver fora do ciclo de vida do app.

---

## 7. Checklist de Validação HID

Antes de concluir qualquer tela ou app novo, verifique:
- [ ] Todos os controles acionáveis por touch e itens de `ui_flex_list` (incluindo somente-leitura, com borda sutil e `ENTER` no-op) respeitam a ordem visual topo → base, esquerda → direita.
- [ ] Ao entrar sem foco, `DOWN` vai para o 1º item (topo) e `UP` vai para o último item (base), sem wraparound nos extremos.
- [ ] Sliders usam edição explícita (`ENTER` → `←`/`→` ±5% → `ENTER`/`BACK`).
- [ ] `BACK` respeita `hid_resolve_back_action()` (sub-tela → página anterior → confirmação de saída → volta ao app; `ENTER` na confirmação sai).
- [ ] Borda de foco some ao usar touch e reaparece ao usar teclado/joystick.
- [ ] Testes unitários/fronteira (`test_hid_input.c`) e fluxo E2E no simulador (`pc_simulator --smoke-test`) passam sem vazamentos e sem warnings.
