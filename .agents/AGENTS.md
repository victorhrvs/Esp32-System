# Diretrizes e Regras do Projeto (ESP32-S3 Modular System & Launcher)

## Build e Flash

Sempre utilize o ambiente do ESP-IDF:

* **Build**:
  ```powershell
  . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build
  ```
* **Flash**:
  ```powershell
  . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py flash
  ```
* **Monitor Serial**:
  ```powershell
  . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py monitor
  ```

> [!IMPORTANT]
> Sempre execute a build após modificações no código-fonte e mantenha **zero warnings** nos arquivos do projeto.

## Convenções de Código

* Use `ESP_LOGI` / `ESP_LOGW` / `ESP_LOGE` com `static const char *TAG = "...";` em cada `.c`.
* Evite alocações dinâmicas em timers/loops. Em apps, aloque todo o contexto no `on_start()` e libere tudo no `on_stop()`.
* Nunca bloqueie a thread LVGL com `vTaskDelay`. Use `lv_timer_create` ou tasks separadas e proteja chamadas externas com `lvgl_port_lock()` / `lvgl_port_unlock()`.
* Bluetooth (`ble_service`) e Wi-Fi (`wifi_service`) são **sob demanda** via `*_acquire()` / `*_release()`. Não inicialize rádios no boot.
* Use `ui_flex_list` em vez dos widgets depreciados `lv_list_*`.
* Para rotação em tempo de execução, use apenas `lv_display_set_rotation()` (o LVGL 9 ajusta o touch automaticamente; não inverta `mirror_x/y` manualmente).
* Siga o design system em `.agents/skills/lvgl-automotive-design/SKILL.md`, as regras de arquitetura em `.agents/skills/arquitetura/SKILL.md`, o catálogo de APIs compartilhadas em `.agents/skills/system-api/SKILL.md`, o ciclo de apps em `.agents/skills/app-management/SKILL.md`, as regras de testes e validação em `.agents/skills/testing-validation/SKILL.md`, a navegação multi-entrada/HID em `.agents/skills/hid-input-navigation/SKILL.md`, os limites e cuidados de hardware em `.agents/skills/hardware/SKILL.md`, o controle de versões e releases em `.agents/skills/release-versioning/SKILL.md` e, para o aplicativo OBD2/integração Android, `.agents/skills/app-obd2/SKILL.md`.
* Sempre que criar, modificar ou remover recursos/APIs compartilhadas em `components/core/`, `components/services/` ou `components/drivers/system_hal/`, atualize `.agents/skills/system-api/SKILL.md` e `.agents/skills/system-api/references/api-catalog.md`.
