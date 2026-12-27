# Design Tokens e Padrões LVGL 9.6 (`320×172` — ESP32-S3)

## 1. Tokens de Cor

| Papel | RGB | Uso |
| :--- | :--- | :--- |
| Fundo App / Condução | `(0, 0, 0)` | Telas de execução ao vivo e interior dos anéis |
| Fundo Utilitário | `(18, 18, 24)` | Launcher, System Info, Settings, BLE Scan |
| Fundo Aviso Saída | `(24, 16, 18)` | Tela `Exit App` (`Col 0`) |
| Barra de Título | `(30, 32, 44)` | Cabeçalho `30 px` |
| Container / Lista | `(22, 22, 30)` | Fundo de `ui_flex_list` |
| Borda Container | `(45, 47, 60)` | Borda `1 px` |
| Botão / Card | `(35, 35, 48)` | Cards do launcher e botões de lista |
| Borda Botão | `(60, 60, 80)` | Borda `1 px` |
| Fundo Barra / Inativo | `(48, 48, 48)` | Trilha de `lv_bar`, marcador inativo ou sensor sem dados |
| Borda Barra / Anel | `(63, 63, 63)` / `(117, 117, 117)` / `(110, 110, 110)` | Contorno de `lv_bar` (`2 px`) e anéis |
| Borda Dynamic Island | `(75, 75, 82)` | Borda `1 px` em pílula preta flutuante |
| Legenda / Ticks | `(89, 89, 89)` | Rótulos secundários, nomes de eixos e marcas |
| Texto Auxiliar | `(180, 190, 220)` | Status, subtítulos e valores secundários |
| Texto Valor | `(220, 220, 220)` | Leituras numéricas (`(205, 205, 205)` no hero) |
| Texto Primário | `(240, 240, 240)` | Labels principais e botões |
| Seguro / Ativo / Eco | `(0, 168, 89)` | Indicador positivo / OK / GPS válido |
| Atenção / Moderado | `(255, 200, 0)` | Zona intermediária |
| Aviso Térmico / Carga | `(255, 160, 0)` | Avisos / ação pendente / carga alta |
| Crítico / Erro / Saída | `(230, 0, 0)` | Saída / erro / crítico |
| Frio / Ação / Prioridade | `(0, 86, 165)` | Seleção / borda de prioridade (`4 px`) / frio |
| Alerta Texto Topo | `(255, 50, 50)` | Texto de aviso acima de medidores |
| Alerta Crítico Piscante | `(180, 20, 20)` | Alternado a cada `250 ms` em superaquecimento |

## 2. Medidas de Referência (`320×172`)

- Barra de título utilitária: `320 × 30 px`
- Lista flexível: `304 × 106 px` (ou `304 × 130 px` sem barra de status)
- Card do Launcher horizontal: `94 × 104 px`, `radius = 13`, *squircle* `42 × 42 px` (`radius = 11`), espaçamento `8 px`, margem lateral `10 px` (3 cards = `320 px`)
- Dots de paginação: `6 px` inativo / `18×6 px` ativo (`RGB(10, 132, 255)`), centralizados em `Y = -6` (horizontal) / `-8` (vertical) da base
- Alvos de toque `< Voltar`: `lv_obj_set_ext_click_area(btn, 10)`
- Grid de 4 colunas (OBD2 / telemetria): centros em `X = 40, 120, 200, 280` (passo `80 px`)
- Barra vertical em cápsula: `14 × 110 px`, `LV_RADIUS_CIRCLE`, `Y = 30`, ticks a `+4 px` à direita (`8 px` major / `4 px` minor, `2 px` espessura)
- Indicador circular compacto: anel externo `30 × 30 px` (borda `2 px`), ponto interno `20 × 20 px`
- Dynamic Island: `72 × 24 px`, `Y = 2`, `LV_RADIUS_CIRCLE`, borda `1 px`
- Barra TPS (tela de eficiência): `TPS_BAR_X = 248`, `TPS_BAR_Y = 34`, `14 × 110 px`, faixa `0..60%`

### Medidas de Referência (`172×320` — Vertical)

- Barra de título utilitária: `172 × 30 px`, botão `<` `32 × 22 px`, título alinhado em `X = 38`, largura `128 px` (`DOTS`)
- Lista flexível: `164 × 262 px` (System Info) ou `164 × 262 px` (Settings/OBD2 sub-telas com status embaixo), fonte `montserrat_10`, `pad_hor = 6`, switch `34 × 18 px`
- Launcher vertical (Bento): fundo `RGB(11, 13, 18)`, status `172 × 22 px`, relógio hero `172 × 42 px`, área de cards `172 × 226 px` (`Y = 72`): **3 apps (1+2)** = destaque `156 × 82 px` + 2 cards `74 × 116 px`; **4 apps (2×2)** = `74 × 98 px`
- `lv_msgbox` modal: largura `160 px`
- OBD2 Dashboard (2×2): células `82 × 138 px` em `(2, 32)`, `(88, 32)`, `(2, 176)`, `(88, 176)`, barra `14 × 98 px`
- OBD2 Eficiência: cabeçalho em 2 linhas (`Y = 4..40`), gráfico `172 × 182 px` (`Y = 44`), barra horizontal TPS `152 × 14 px` (`Y = 258`) com colchetes verdes superior/inferior
- OBD2 Velocímetro: hero `montserrat_48` com `transform_scale = 384` (`1.5×`) + `"km/h"` e 4 círculos em linha (`cx = 21, 64, 107, 150`, anel `26 × 26`, ponto `16 × 16`, `Y = 242`)

## 3. Interpolação Linear RGB

```c
static void ui_lerp_rgb(float t,
                        uint8_t r0, uint8_t g0, uint8_t b0,
                        uint8_t r1, uint8_t g1, uint8_t b1,
                        uint8_t *r_out, uint8_t *g_out, uint8_t *b_out)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    *r_out = (uint8_t)(r0 + (r1 - r0) * t);
    *g_out = (uint8_t)(g0 + (g1 - g0) * t);
    *b_out = (uint8_t)(b0 + (b1 - b0) * t);
}
```

## 4. Dirty-Check de Label

```c
static void set_label_if_changed(lv_obj_t *lbl, char *cache, size_t cache_sz, const char *text)
{
    if (lbl == NULL || text == NULL) {
        return;
    }
    if (strcmp(cache, text) != 0) {
        snprintf(cache, cache_sz, "%s", text);
        lv_label_set_text(lbl, cache);
    }
}
```

## 5. Diretriz para Gráficos de Tendência e Janela Ideal

- Fundo sempre `#000000` em condução; grades discretas entre `RGB(35, 35, 42)` e `RGB(89, 89, 89)`.
- Linha de meta/curva esperada em branco/cinza discreto (`RGB(220, 220, 220)`), reservando cor saturada ao valor vivo e ao delta.
- Janela ideal dinâmica (ex.: borboleta/TPS) em verde `RGB(0, 168, 89)` translúcido ou colchetes finos.
- Alerta piscante (`250 ms`) exclusivo para risco real (ex.: arrefecimento `> 102 °C`).
