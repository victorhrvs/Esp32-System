---
name: lvgl-automotive-design
description: >-
  Diretrizes gerais de design, ergonomia automotiva e implementacao em LVGL 9.6 para o display Waveshare ESP32-S3-Touch-LCD-1.47 (320x172). Use sempre que criar, refatorar ou prototipar novas telas, cards do launcher, menus, popups ou aplicativos neste projeto para manter consistencia visual e fluidez.
---

# Design System LVGL 9.6 (ESP32-S3 320×172)

Esta skill define a linguagem visual e as regras técnicas para o display horizontal de 1,47" (`320×172` px, LVGL 9.6) no **ESP32-S3-Touch-LCD-1.47**.

Para tabelas exatas de cores RGB, dimensões e snippets em C, consulte [Design Tokens e Padrões LVGL](./references/design-tokens.md).

---

## 1. Ergonomia Automotiva (Leitura em 0,5 s)

- **Tela ativa durante condução**: projete cada visualização para leitura rápida (~0,5 s).
- **Hierarquia em 3 níveis**:
  1. **Dado principal / Hero**: leitura numérica imediata ou estado central.
  2. **Tendência / Feedback de cor**: barra, arco ou delta colorido que responde antes mesmo de ler o texto.
  3. **Contexto secundário**: legendas, unidades e escalas discretas sem competir com o dado vivo.
- **Zero poluição**: evite bordas grossas decorativas, sombras pesadas e excesso de texto em telas de telemetria.

---

## 2. Dois Modos Visuais (Superfícies)

1. **Telas de App / Condução / Telemetria** (ex.: Velocímetro, Dashboard OBD2, Curva de Eficiência):
   - Fundo **preto puro** `RGB(0, 0, 0)` para máximo contraste noturno.
   - Sem barra de título fixa desperdiçando espaço vertical e sem scrollbars.
   - Cores saturadas apenas nos indicadores ativos; textos e molduras permanecem neutros.
2. **Launcher, System Info, Configurações e Sub-telas**:
   - Fundo **grafite escuro** `RGB(18, 18, 24)` com barra superior de `30 px` (`RGB(30, 32, 44)`).
   - Containers de lista (`ui_flex_list`) em `RGB(22, 22, 30)` (`radius = 6`, borda `1 px` `RGB(45, 47, 60)`).
   - Cards e itens de lista em `RGB(35, 35, 48)` (`radius = 6`, borda `1 px` `RGB(60, 60, 80)`).

---

## 3. Convenções das Telas do Sistema

- **Launcher horizontal**: fundo obsidiana `RGB(11, 13, 18)`, barra superior de `28 px` (relógio + data à esquerda; `GPS`, `BT`, `Wi-Fi`, bateria e botão clicável de engrenagem à direita), até **3 cards por página** (`94×104 px`, `radius = 13`), gradiente vertical suave + borda `1 px` tingida na cor do app, ícone *squircle* (`42×42`, `radius = 11`), título `montserrat_12`, subtítulo `montserrat_10` e pontos de paginação na base.
- **Tela de Saída de App (`Col 0`)**: fundo `RGB(24, 16, 18)` com ícone/borda de aviso em âmbar/vermelho, instrução clara de toque para sair e dica de swipe para retornar sem pausar.
- **System Info**: cabeçalho com ícones de status (`GPS`, `SD`, `BT`, `Wi-Fi`), lista `ui_flex_list` com telemetria (`Hora`, `Chip`, `Temp`, `Freq`, `Brilho`, `RAM`, `PSRAM`, `Flash`, `SD`, `Bateria`), slider de brilho e itens de rodapé (`Config. <App>`, `Configurações`, `Voltar ao Launcher`).
  - Ícone `GPS`: `LV_OPA_30` branco (desconectado), `LV_OPA_COVER` branco (celular conectado sem fix), `LV_OPA_COVER` verde `RGB(0, 168, 89)` (GPS/velocidade válidos).
- **Sub-telas empilhadas**: botão `< Voltar` no canto superior esquerdo da barra de título de `30 px` (`lv_obj_set_ext_click_area(btn, 10)`), além de swipe para a direita retornando 1 nível.

---

## 4. Geometria de Telemetria Automotiva

- **Grid 4 colunas** em `320×172`: centros em `X = 40, 120, 200, 280` (passo `80 px`).
- **Barras verticais em cápsula**: `14×110 px`, `LV_RADIUS_CIRCLE`, `Y = 30`, borda `2 px` (`4 px` azul `RGB(0, 86, 165)` quando selecionada/priorizada), 11 *ticks* à direita (`2 px` espessura, `8 px` major / `4 px` minor, `RGB(89, 89, 89)`).
- **Indicadores circulares compactos**: anel externo `30×30 px` (borda `2 px` `RGB(110, 110, 110)`) + ponto interno `20×20 px` + valor abaixo.
- **Dynamic Island (pílula de velocidade)**: `56..72×24 px`, `Y = 2`, `LV_RADIUS_CIRCLE`, fundo `RGB(0, 0, 0)`, borda `1 px` `RGB(75, 75, 82)`, clique abre Velocímetro.
- **Velocímetro hero**: `montserrat_48` com `transform_scale = 512` centralizado acima dos 4 indicadores circulares.
- **Gráfico de eficiência (`LV_EVENT_DRAW_MAIN`)**: ~68% esquerda para curva esperada vs. trilha `0–10s`, direita para barra vertical TPS com colchetes verdes da faixa ideal.

---

## 5. Semântica de Cores e Tipografia

- **Seguro / Ativo / Ideal / Eco**: Verde `RGB(0, 168, 89)`
- **Atenção / Moderado / Standby**: Amarelo `RGB(255, 200, 0)` / Âmbar `RGB(255, 160, 0)`
- **Crítico / Erro / Saída**: Vermelho `RGB(230, 0, 0)`
- **Frio / Destaque / Prioridade**: Azul `RGB(0, 86, 165)`
- **Inativo / Sem Dados**: Cinza `RGB(48, 48, 48)` com `"--"`
- **Alerta Textual Topo**: Vermelho vivo `RGB(255, 50, 50)`
- **Alerta Crítico Piscante** (ex.: superaquecimento `> 102 °C`): `RGB(180, 20, 20)` alternado a cada `250 ms`
- Prefira **interpolação linear RGB** em faixas contínuas de sensores.

Fontes permitidas (`lv_font_montserrat_*`): `10` (legendas/eixos/dicas), `12` (valores/itens/status), `14` (títulos), `16` (sub-destaques/Dynamic Island), `20`/`24` (ícones/números médios), `48` (valor principal).

---

## 6. Modo Vertical (`172×320`) e Rotação Global (4 Ângulos)

O sistema suporta rotação global persistida em NVS nos ângulos **`0°`**, **`90°`**, **`180°`** e **`270°`**:
- **Horizontal (`90°` / `270°`)**: `320×172` px (`narrow = false`), gap JD9853 `(0, 34)`.
- **Vertical (`0°` / `180°`)**: `172×320` px (`narrow = true`), gap JD9853 `(34, 0)`.

Regras obrigatórias de responsividade:
1. **Leia sempre a resolução via `lv_display_get_default()`** (`lv_display_get_horizontal_resolution` / `lv_display_get_vertical_resolution`), nunca `lv_obj_get_width(parent)` antes do layout pass (pode retornar `0`). Em sub-telas, a altura útil do corpo é `dh - 30`.
2. **Launcher em `172×320`**: fundo obsidiana `RGB(11, 13, 18)`, barra de status slim (`172×22`: data + `GPS`/`BT`/`Wi-Fi`/bateria), relógio hero `montserrat_24` + botão clicável de engrenagem (`38×26`), layout **Bento inteligente**: 3 apps → **1+2** (card destaque `156×82` + 2 verticais `74×116`), 4 apps → grade **2×2** (`74×98`), 1–2 apps → cards horizontais (`156×84`). Cada app usa cor distinta, gradiente vertical, borda `1 px` tingida, ícone *squircle* e subtítulo curto (`app_desc_t.subtitle`).
3. **System Info e listas em `172×320`**: fonte `montserrat_10`, `pad_hor = 6`, chaves concisas (`RAM`, `SD`, `Sincr. Bluetooth`, `Auto-recon. HID`), switches `34×18 px`, `lv_msgbox` com largura `160 px` e labels longos com `LV_LABEL_LONG_MODE_WRAP` ou `DOTS`.
4. **OBD2 em `172×320`**:
   - **Dashboard**: Dynamic Island no topo + grade **2×2** de cápsulas verticais (`82×138 px`, barra `14×98 px`, ticks à direita, nome rotacionado curto e alerta piscante `> 102 °C`).
   - **Eficiência**: layout empilhado (métricas no topo, gráfico `172×182 px` no meio, barra **horizontal** TPS `152×14 px` na base com colchetes verdes superior/inferior).
   - **Velocímetro**: hero `montserrat_48` com `transform_scale = 384` (`1.5×`) + `"km/h"` acima de 4 indicadores circulares compactos em 1 linha (`43 px` de passo, anel `26×26`, ponto `16×16`).
5. **Relayout seguro**: ao alternar rotação dentro de `LV_EVENT_CLICKED` (ex.: `Configurações` ou `Config. Trackpad`), agende o rebuild via `shell_ui_on_rotation_changed()` (`lv_async_call`) para nunca destruir o widget emissor dentro do próprio callback.
6. **Navegação**: swipe horizontal continua trocando páginas em ambos os modos, preservando o swipe vertical para rolagem de listas.

---

## 7. Regras Obrigatórias LVGL 9.6

1. Use `ui_flex_list_create` / `ui_flex_list_add_button` (nunca `lv_list_*`).
2. Não use APIs depreciadas `lv_obj_has_flag`/`lv_obj_add_flag`/`lv_obj_remove_flag`; use `lv_obj_is_hidden`, `lv_obj_set_hidden`, `lv_obj_is_clickable`, `lv_obj_is_scrollable`.
3. Reutilize estilos `lv_style_t` e chame `lv_style_reset()` no `deinit()` de telas dinâmicas de apps.
4. Faça *dirty-check* com `strcmp` antes de `lv_label_set_text` em timers frequentes.
5. Transições horizontais instantâneas (`LV_ANIM_OFF`) para evitar *screen tearing*.
6. Alvos de toque em movimento devem usar `lv_obj_set_ext_click_area(obj, 12..16)`.
7. Proteja atualizações vindas de outras tasks com `lvgl_port_lock()` / `lvgl_port_unlock()`.
8. Nunca bloqueie a thread LVGL com `vTaskDelay`.
