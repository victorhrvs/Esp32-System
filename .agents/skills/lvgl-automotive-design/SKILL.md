---
name: lvgl-automotive-design
description: >-
  Diretrizes gerais de design, ergonomia automotiva e implementacao em LVGL 9.6 para o display Waveshare ESP32-S3-Touch-LCD-1.47 (320x172). Use sempre que criar, refatorar ou prototipar novas telas, cards do launcher, menus, popups ou aplicativos neste projeto para manter consistencia visual e fluidez.
---

# Design System LVGL 9.6 (ESP32-S3 320×172)

Esta skill define a linguagem visual e as regras técnicas para o display horizontal de 1,47" (`320×172` px, LVGL 9.6) no **ESP32-S3-Touch-LCD-1.47**.

Para tabelas exatas de cores RGB, dimensões e snippets em C, consulte [Design Tokens e Padrões LVGL](./references/design-tokens.md).

---

## 1. Dois Modos Visuais (Superfícies)

1. **Telas de App / Condução / Telemetria**:
   - Fundo **preto puro** `RGB(0, 0, 0)` para máximo contraste noturno.
   - Sem barra de título fixa desperdiçando espaço vertical e sem scrollbars.
   - Cores saturadas apenas nos indicadores ativos; textos e molduras permanecem neutros.
2. **Launcher, System Info, Configurações e Sub-telas**:
   - Fundo **grafite escuro** `RGB(18, 18, 24)` com barra superior de `30 px` (`RGB(30, 32, 44)`).
   - Containers de lista (`ui_flex_list`) em `RGB(22, 22, 30)` (`radius = 6`, borda `1 px` `RGB(45, 47, 60)`).
   - Cards e itens de lista em `RGB(35, 35, 48)` (`radius = 6`, borda `1 px` `RGB(60, 60, 80)`).

---

## 2. Convenções das Telas do Sistema

- **Launcher horizontal**: até **3 cards por página** (`92×106 px`), ícone circular colorido, título em `montserrat_12`, relógio discreto no topo e pontos de paginação na base.
- **Tela de Saída de App (`Col 0`)**: fundo `RGB(24, 16, 18)` com ícone/borda de aviso em âmbar/vermelho, instrução clara de toque para sair e dica de swipe para retornar sem pausar.
- **System Info**: cabeçalho com ícones de status (`SD`, `BT`, `Wi-Fi`), lista `ui_flex_list` com telemetria (`Hora`, `Chip`, `Temp`, `Freq`, `Brilho`, `RAM`, `PSRAM`, `Flash`, `SD`, `Bateria`), slider de brilho e itens de rodapé (`Config. <App>`, `Configurações`, `Voltar ao Launcher`).
- **Sub-telas empilhadas**: botão `< Voltar` no canto superior esquerdo da barra de título de `30 px` (`lv_obj_set_ext_click_area(btn, 10)`), além de swipe para a direita retornando 1 nível.

---

## 3. Semântica de Cores e Tipografia

- **Seguro / Ativo / OK**: Verde `RGB(0, 168, 89)`
- **Atenção / Aviso / Standby**: Amarelo `RGB(255, 200, 0)` / Âmbar `RGB(255, 160, 0)`
- **Crítico / Erro / Saída**: Vermelho `RGB(230, 0, 0)`
- **Destaque / Foco / Seleção**: Azul `RGB(0, 86, 165)`
- **Inativo / Sem Dados**: Cinza `RGB(48, 48, 48)` com `"--"`

Fontes permitidas (`lv_font_montserrat_*`): `10` (legendas/dicas), `12` (valores/itens), `14` (títulos), `16` (sub-destaques), `20`/`24` (ícones/números médios), `48` (valor principal).

---

## 4. Regras Obrigatórias LVGL 9.6

1. Use `ui_flex_list_create` / `ui_flex_list_add_button` (nunca `lv_list_*`).
2. Reutilize `static lv_style_t` inicializados uma vez.
3. Faça *dirty-check* com `strcmp` antes de `lv_label_set_text` em timers frequentes.
4. Transições horizontais instantâneas (`LV_ANIM_OFF`) para evitar *screen tearing*.
5. Proteja atualizações vindas de outras tasks com `lvgl_port_lock()` / `lvgl_port_unlock()`.
6. Nunca bloqueie a thread LVGL com `vTaskDelay`.
