# Design Tokens e Padrões LVGL 9.6 (`320×172` — ESP32-S3)

## 1. Tokens de Cor

| Papel | RGB | Uso |
| :--- | :--- | :--- |
| Fundo App / Condução | `(0, 0, 0)` | Telas de execução ao vivo |
| Fundo Utilitário | `(18, 18, 24)` | Launcher, System Info, Settings, BLE Scan |
| Fundo Aviso Saída | `(24, 16, 18)` | Tela `Exit App` (`Col 0`) |
| Barra de Título | `(30, 32, 44)` | Cabeçalho `30 px` |
| Container / Lista | `(22, 22, 30)` | Fundo de `ui_flex_list` |
| Borda Container | `(45, 47, 60)` | Borda `1 px` |
| Botão / Card | `(35, 35, 48)` | Cards do launcher e botões de lista |
| Borda Botão | `(60, 60, 80)` | Borda `1 px` |
| Texto Auxiliar | `(180, 190, 220)` | Status, subtítulos e valores secundários |
| Texto Primário | `(240, 240, 240)` | Labels principais e botões |
| Seguro / Ativo | `(0, 168, 89)` | Indicador positivo / OK |
| Atenção / Aviso | `(255, 160, 0)` | Avisos / ação pendente |
| Crítico / Erro | `(230, 0, 0)` | Saída / erro / crítico |
| Ação / Foco | `(0, 86, 165)` | Seleção / botão primário |

## 2. Medidas de Referência (`320×172`)

- Barra de título utilitária: `320 × 30 px`
- Lista flexível: `304 × 106 px` (ou `304 × 130 px` sem barra de status)
- Card do Launcher: `92 × 106 px`, espaçamento `10 px`, margem lateral `12 px` (3 cards = `3*92 + 2*10 + 2*12 = 320 px`)
- Dots de paginação: `6 px` inativo / `16×6 px` ativo, centralizados em `Y = -6` da base
- Alvos de toque `< Voltar`: `lv_obj_set_ext_click_area(btn, 10)`

## 3. Dirty-Check de Label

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
