# Mapeamento HID e Guia de Desenvolvimento de Apps

Referência técnica complementar à skill [hid-input-navigation](../SKILL.md).

---

## 1. Tabela de Mapeamento de Dispositivos

### 1.1 Teclado (BLE HOGP & Simulador PC)

| Tecla Física | HID Usage ID | Ação no Sistema |
| :--- | :--- | :--- |
| `↑` / `↓` / `←` / `→` | `0x52` / `0x51` / `0x50` / `0x4F` | `HID_ACTION_UP/DOWN/LEFT/RIGHT` |
| `Enter` / `KP Enter` | `0x28` / `0x58` | `HID_ACTION_ENTER` |
| `Space` | `0x2C` | `HID_ACTION_ENTER` |
| `Esc` | `0x29` | `HID_ACTION_BACK` |
| `Page Up` / `Page Down` | `0x4B` / `0x4E` | `HID_ACTION_PAGE_PREV` / `HID_ACTION_PAGE_NEXT` |
| `H` *(simulador/atalho)* | `0x0B` | `HID_ACTION_HOME` |

### 1.2 Joystick / Gamepad (XInput, WinMM e BLE Gamepad)

| Controle | Mapeamento | Ação no Sistema |
| :--- | :--- | :--- |
| D-pad | `UP/DOWN/LEFT/RIGHT` | `HID_ACTION_UP/DOWN/LEFT/RIGHT` |
| Analógico Esquerdo | Deadzone `350`, histerese `220`, atraso inicial `380 ms`, repetição `130 ms` | `HID_ACTION_UP/DOWN/LEFT/RIGHT` |
| Botão Inferior (A / Cruz) | South | `HID_ACTION_ENTER` |
| Botão Esquerdo (X / Quadrado) | West | `HID_ACTION_BACK` |
| Botão Direito (B / Círculo) | East | `HID_ACTION_ACTION_A` (livre para apps) |
| Botão Superior (Y / Triângulo) | North | `HID_ACTION_ACTION_B` (livre para apps) |
| Ombro Esquerdo / Direito | LB / RB (`L1` / `R1`) | `HID_ACTION_PAGE_PREV` / `HID_ACTION_PAGE_NEXT` |
| Menu / Home | `Start` / `Guide` | `HID_ACTION_HOME` |

> **Hardware ESP32-S3**: suporta exclusivamente **Bluetooth Low Energy (BLE / HOGP)** via NimBLE (`esp_hidh`). Controles/teclados apenas Bluetooth Classic (BR/EDR) não conectam diretamente no ESP32-S3.

### 1.3 Mouse (BLE HOGP)

- Deslocamento relativo `(dx, dy)` move o cursor em `lv_layer_sys()` com clamp em `[0, width-1] x [0, height-1]`.
- Botão esquerdo gera `LV_INDEV_STATE_PRESSED` / `RELEASED` no pointer indev dedicado (compatível com clique em botões e swipe horizontal).
- Roda vertical (`wheel`) rola o container vertical focado/sob o cursor em passos de `24 px`.

---

## 2. Contrato `on_hid_event` em `app_desc_t`

Definido em `components/core/include/app_manager.h` e `components/core/include/hid_input.h`:

```c
typedef enum {
    HID_SRC_TOUCH = 0,
    HID_SRC_KEYBOARD,
    HID_SRC_MOUSE,
    HID_SRC_GAMEPAD,
} hid_source_t;

typedef enum {
    HID_ACTION_NONE = 0,
    HID_ACTION_UP,
    HID_ACTION_DOWN,
    HID_ACTION_LEFT,
    HID_ACTION_RIGHT,
    HID_ACTION_ENTER,
    HID_ACTION_BACK,
    HID_ACTION_PAGE_PREV,
    HID_ACTION_PAGE_NEXT,
    HID_ACTION_HOME,
    HID_ACTION_ACTION_A,   /* Botao direito (East) */
    HID_ACTION_ACTION_B,   /* Botao superior (North) */
} hid_action_t;

typedef struct {
    hid_action_t action;
    hid_source_t source;
    bool pressed;          /* true = down/repeat, false = release */
    bool is_repeat;
    int16_t axis_x;        /* -1000..1000 quando aplicavel */
    int16_t axis_y;
    uint32_t timestamp_ms;
} hid_event_t;
```

### Exemplo mínimo de handler no app

```c
static bool my_app_on_hid_event(const hid_event_t *ev)
{
    if (!ev || !ev->pressed || !s_ctx) {
        return false;
    }

    if (ev->action == HID_ACTION_ACTION_A) {
        /* Ex.: alternar modo ou zerar parcial */
        my_app_toggle_mode();
        return true;
    }

    if (ev->action == HID_ACTION_BACK && s_ctx->subpanel_open) {
        /* Consome BACK apenas enquanto um sub-painel interno estiver aberto */
        my_app_close_subpanel();
        return true;
    }

    /* Demais acoes seguem o shell padrao (foco, paginas e confirmacao de saida) */
    return false;
}
```

---

## 3. Pareamento e Gestão BLE HID no Sistema

- **Limite simultâneo**: até **2 conexões HID** ativas ao mesmo tempo (ex.: teclado + mouse).
- **Persistência**: lista de até **4 dispositivos pareados** em NVS (`system_config_storage`), com ações *Conectar*, *Desconectar* e *Esquecer*.
- **Auto-reconexão**: toggle `"Auto-reconectar HID"` em `Configurações`. Se desligado **ou** sem dispositivos pareados, o rádio BLE permanece desligado no boot (`refcount == 0`).
- **Passkey**: dispositivos que exigem MITM exibem popup modal de **6 dígitos** sobre a tela até a conclusão ou falha da negociação.

---

## 4. Checklist de Testes para Mudanças HID

1. **Testes unitários (`components/core/test/test_hid_input.c`)**:
   - `hid_resolve_back_action()` em todos os estados (sub-tela, `System Info`, página `2..N`, página `1`, `Col 0` Exit Confirm, modal, slider edit, OTA busy).
   - `hid_stick_nav_step()` com deadzone, histerese, atraso inicial, repetição e wraparound `uint32_t`.
   - `hid_focus_sort_items()` e `hid_focus_step()` (ordem visual topo→base/esq→dir, bloco de container rolável vs controle fixo inferior, tolerância de linha `±10 px`, foco inicial `DOWN=0`/`UP=last`, parada nos extremos sem wraparound e bordas horizontais `EDGE_LEFT`/`EDGE_RIGHT`).
   - Parsers de boot report de teclado, mouse e gamepad (incluindo buffers `NULL`/curtos).
2. **Testes unitários BLE/Storage (`test_ble_service.c`, `test_system_config_storage.c`)**:
   - Limite de 2 conexões simultâneas e rejeição da 3ª.
   - `refcount` mantido enquanto houver HID conectado.
   - `ble_service_boot_auto_reconnect()` mantém BLE desligado com 0 pareados ou toggle `false`.
   - CRUD/capacidade de `system_paired_hid_t` (`N = 4`, `N+1`).
3. **E2E no simulador (`pc_simulator --smoke-test`)**:
   - Navegação por setas em ordem visual (incluindo itens não clicáveis de `ui_flex_list` com `ENTER` no-op, `< Voltar` como 1º item nas sub-telas, `UP` direto para o último item/slider e parada nos extremos), troca de página na borda, foco visível no teclado/joystick e oculto no touch.
   - Edição explícita de slider (`ENTER` → `LEFT`/`RIGHT` ±5% → `ENTER`).
   - `BACK` em sub-tela, página `2`, página `1` (abre Exit Confirm), `BACK` novamente (volta ao app sem parar), `ENTER` na confirmação (fecha app).
   - Cursor BLE mouse visível ao conectar e oculto ao desconectar.
