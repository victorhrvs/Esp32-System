# Catálogo Completo de APIs Compartilhadas do Sistema

> [!IMPORTANT]
> Mantenha este arquivo sincronizado com os headers públicos em `components/core/include/`, `components/services/*/include/` e `components/drivers/system_hal/include/`. Sempre que uma assinatura, struct, enum ou constante mudar no código, atualize a seção correspondente aqui e o resumo em [SKILL.md](../SKILL.md).

---

## 1. Camada Core / UI

### 1.1 `shell_ui` — [shell_ui.h](../../../../components/core/include/shell_ui.h)
* **Constantes:** `SHELL_SWIPE_CANCEL_DIST = 12`, `SHELL_SWIPE_MIN_DX = 36`.
* **Enums/Structs:** `shell_swipe_dir_t` (`NONE`, `LEFT`, `RIGHT`), `shell_gesture_lock_t`, `shell_swipe_tracker_t`, `shell_subscreen_t` (`NONE`, `SETTINGS`, `WIFI_CONFIG`, `BT_CONFIG`, `BLE_SCAN`, `ROTATION` [Tela e Rotação], `THEMES`, `ADVANCED`, `APP_SETTINGS`, `OTA`, `GITHUB_OTA`, `WIFI_LOGS`, `SD_LOGS`), `shell_ui_config_t` (inclui `has_rotation_sensor`, `get_auto_rotation`, `set_auto_rotation`, `on_set_brightness(brightness, persist)`, `on_display_settings_changed`).
* **Funções públicas:**
  * Ciclo de vida e navegação: `shell_ui_init()`, `shell_ui_refresh_launcher()`, `shell_ui_on_rotation_changed()`, `shell_ui_deinit()`, `shell_ui_open_app()`, `shell_ui_exit_app()`, `shell_ui_goto_col()`, `shell_ui_navigate_swipe()`, `shell_ui_push_subscreen()`, `shell_ui_pop_subscreen()`, `shell_ui_handle_home_button()`, `shell_ui_get_current_col()`, `shell_ui_get_total_cols()`, `shell_ui_get_subscreen_depth()`, `shell_ui_get_top_subscreen()`, `shell_ui_wants_keep_screen_on()`.
  * Swipe puro (host-testável): `shell_evaluate_swipe()`, `shell_swipe_tracker_reset()`, `shell_swipe_tracker_begin()`, `shell_swipe_tracker_move()`, `shell_swipe_tracker_end()`.
  * HID / Mouse / Passkey / Foco: `shell_ui_handle_hid_event()`, `shell_ui_handle_mouse_report()`, `shell_ui_set_mouse_visible()`, `shell_ui_is_mouse_visible()`, `shell_ui_get_mouse_pos()`, `shell_ui_show_passkey_popup()`, `shell_ui_hide_passkey_popup()`, `shell_ui_is_passkey_popup_visible()`, `shell_ui_is_focus_visible()`, `shell_ui_is_focused_clickable()`, `shell_ui_is_slider_editing()`, `shell_ui_get_focus_index()`, `shell_ui_get_focus_count()`.
  * Sub-telas (status bar adaptativa sem `< Voltar`): `shell_ui_get_subscreen_header_height(bool narrow)` (`46 px` vertical / `26 px` horizontal), `shell_ui_get_subscreen_body_height()`.
  * **Teclado virtual único:** `shell_ui_show_keyboard(const ui_keyboard_opts_t *opts, ui_keyboard_cb_t cb, void *user_data)`, `shell_ui_close_keyboard()`, `shell_ui_is_keyboard_open()`, `shell_ui_handle_text_input(char ch)`.
  * **Popup único de confirmação:** `ui_confirm_opts_t` (`title`, `message`, `confirm_label`, `cancel_label`, `destructive`), `ui_confirm_cb_t`, `shell_ui_show_confirm()`, `shell_ui_close_confirm()`, `shell_ui_is_confirm_open()` (fecha o modal antes de invocar o callback; foco HID inicial em `Cancelar`).
  * **Visualizador modal paginado de SD:** `SHELL_SD_MODAL_PAGE_SIZE = 20`, `ui_sd_files_opts_t` (`title`, `suffix_filter`), `shell_ui_calc_sd_page_count()`, `shell_ui_clamp_sd_page()`, `shell_ui_show_sd_files_modal()`, `shell_ui_close_sd_files_modal()`, `shell_ui_is_sd_files_modal_open()`, `shell_ui_get_sd_files_modal_page()`, `shell_ui_get_sd_files_modal_page_count()` (streaming via `readdir()` sob `storage_service_sdcard_lock`, RAM `O(1)`, 25 itens mock no PC Simulator).
* **Notas:** Chamar apenas na thread LVGL (ou sob `lvgl_port_lock()`). Quando em modo vertical (`< 240 px`), `shell_ui_show_keyboard()` rotaciona temporariamente para paisagem (`320×172`) para `TEXT`/`PASSWORD` e restaura ao fechar **sem** recriar a tela subjacente.

### 1.2 `ui_keyboard` — [ui_keyboard.h](../../../../components/core/include/ui_keyboard.h)
* **Enums/Structs:**
  * `ui_keyboard_mode_t`: `UI_KBD_MODE_TEXT`, `UI_KBD_MODE_PASSWORD`, `UI_KBD_MODE_NUMBER`, `UI_KBD_MODE_HEX_MAC`.
  * `ui_keyboard_opts_t`: `title`, `initial_text`, `placeholder`, `mode`, `max_len` (`0` → `64`), `allow_empty`.
  * `ui_keyboard_preview_rect_t`: `x`, `y`, `w`, `h`.
  * `ui_keyboard_cb_t`: `void (*)(bool confirmed, const char *text, void *user_data)`.
* **Funções puras (host-testáveis):** `ui_keyboard_needs_landscape()`, `ui_keyboard_char_allowed()`, `ui_keyboard_sanitize_text()`, `ui_keyboard_calc_preview_rect()`, `ui_keyboard_hit_test_grid()`.
* **Funções visuais (usadas via `shell_ui`):** `ui_keyboard_open()`, `ui_keyboard_close()`, `ui_keyboard_is_open()`, `ui_keyboard_handle_hid_event()`, `ui_keyboard_on_touch_activity()`, `ui_keyboard_get_text()`, `ui_keyboard_is_password_visible()`, `ui_keyboard_toggle_password_visibility()`, `ui_keyboard_is_preview_visible()`, `ui_keyboard_get_preview_text()`.
* **Notas:** Alocado em `lv_layer_top()` ao abrir e destruído ao fechar (**0 B RAM em repouso**). `HEX_MAC` converte `a–f` para maiúsculas automaticamente. Todas as teclas usam `LV_BUTTONMATRIX_CTRL_CLICK_TRIG` (disparo ao soltar), `NO_REPEAT` exceto em `LV_SYMBOL_BACKSPACE`, troca ao vivo de tecla ao deslizar o dedo antes de soltar (cancelando fora da matriz) e bolha de preview ampliada `42 px` acima do ponto de toque (clampeada nas bordas).

### 1.3 `ui_flex_list` — [ui_flex_list.h](../../../../components/core/include/ui_flex_list.h)
* **Funções públicas:** `ui_flex_list_create(lv_obj_t *parent)`, `ui_flex_list_add_button(lv_obj_t *list, const char *symbol_icon, const char *txt)`, `ui_flex_list_add_switch(lv_obj_t *list, const char *txt, bool checked, lv_event_cb_t on_change_cb, void *user_data)`, `ui_flex_list_bind_switch_row(lv_obj_t *row, lv_obj_t *sw)`, `ui_flex_list_is_item(lv_obj_t *obj)`.
* **Notas:** Substitui `lv_list_*`. Em switches, a **linha inteira** é clicável (`lv_button`) e o `lv_switch` interno tem `clickable = false`, evitando duplo toggle e facilitando toque/HID.

### 1.3b `ui_fonts` — [ui_fonts.h](../../../../components/core/include/ui_fonts.h)
* **Fontes globais:** `ui_font_10`, `ui_font_12`, `ui_font_14`, `ui_font_16` (cópias de `lv_font_montserrat_*` com `.fallback = &ui_font_latin1_*` para `U+00A0..U+00FF`).
* **Inicialização:** `ui_fonts_init()` (idempotente; chamado em `shell_ui_init()`).
* **Gerador:** `tools/gen_ptbr_fonts.c` (Win32 GDI a partir do `Montserrat-Medium.ttf` embutido do LVGL).

### 1.3c `ui_status_bar` — [ui_status_bar.h](../../../../components/core/include/ui_status_bar.h)
* **Constantes:** `UI_STATUS_BAR_HEIGHT_H = 26`, `UI_STATUS_BAR_HEIGHT_V = 22`.
* **Enums/Structs:** `ui_status_bar_mode_t` (`LAUNCHER_H`, `LAUNCHER_V`, `TITLE`, `CLOCK_ONLY`), `ui_status_bar_t`.
* **Funções públicas:** `ui_status_bar_voltage_to_pct(float voltage_v)`, `ui_status_bar_get_height(bool narrow)`, `ui_status_bar_create()`, `ui_status_bar_update()`, `ui_status_bar_get_rendered_gps_state()`.
* **Notas:** Visual monocromático (`#0F131C`, linha `1 px` `#242A38`, ativos `#DCE3EC`, GPS sem fix `#8E98A8`, inativos `#4A5363` ou ocultos conforme NVS); `ui_status_bar_voltage_to_pct()` usa tabela linear por partes LiPo 1S de 9 pontos (`3.30 V=0%`, `3.75 V=50%`, `4.20 V=100%`). Preenchimento interno da bateria sem borda fica verde `#00B865` quando `battery_charging == true`, ou vermelho `#E53935` (com label vermelho) quando `bat_pct <= 20` ou `<= 3.45 V` fora de carga.

### 1.4 `app_manager` — [app_manager.h](../../../../components/core/include/app_manager.h)
* **Constantes:** `APP_MAX_COUNT = 12`, `APP_MAX_TRIGGERS = 8`, `APP_MAX_PAGES = 6`.
* **Enums/Structs:**
  * `app_orientation_t`: `APP_ORIENTATION_SYSTEM`, `APP_ORIENTATION_PORTRAIT_0`, `APP_ORIENTATION_PORTRAIT_180`, `APP_ORIENTATION_LANDSCAPE`.
  * `app_multitouch_state_t`: `count`, `x[2]`, `y[2]`, `sim_wheel`, `sim_rbutton`.
  * `app_runtime_api_t`: `request_exit_to_launcher`, `notify_activity`, `goto_page`, `open_app_settings`, `set_display_orientation`, `get_multitouch`.
  * `app_desc_t`: metadados (`id`, `name`, `subtitle`, `icon_symbol`, `accent_color_hex`, `page_count`, `capture_touch_gestures`) e callbacks (`on_start`, `on_stop`, `on_create_page`, `on_destroy_page`, `on_open_settings`, `on_close_settings`, `on_orientation_changed`, `wants_keep_screen_on`, `on_periodic_tick`, `on_hid_event`).
  * `app_trigger_t`, `app_manager_hooks_t`.
* **Funções públicas:** `app_manager_init()`, `app_manager_reset()`, `app_manager_register()`, `app_manager_get_count()`, `app_manager_get_at()`, `app_manager_find_by_id()`, `app_manager_launch()`, `app_manager_stop_active()`, `app_manager_get_active()`, `app_manager_wants_keep_screen_on()`, `app_manager_tick()`, `app_manager_dispatch_hid()`, `app_manager_register_trigger()`, `app_manager_poll_triggers()`.
* **Notas:** Garante **apenas 1 app ativo** por vez (`on_stop()` do anterior roda antes do `on_start()` do novo). Gatilhos disparam apenas na borda de subida.

### 1.5 `hid_input` — [hid_input.h](../../../../components/core/include/hid_input.h)
* **Constantes:** `HID_STICK_DEADZONE = 350`, `HID_STICK_HYSTERESIS = 220`, `HID_STICK_DELAY_MS = 380`, `HID_STICK_REPEAT_MS = 130`, `HID_FOCUS_ROW_TOLERANCE_PX = 10`.
* **Enums/Structs:** `hid_source_t` (`TOUCH`, `KEYBOARD`, `MOUSE`, `GAMEPAD`), `hid_action_t` (`NONE`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `ENTER`, `BACK`, `PAGE_PREV`, `PAGE_NEXT`, `HOME`, `ACTION_A`, `ACTION_B`, `TEXT_CHAR`), `hid_event_t` (inclui `text_char`), `hid_mouse_state_t`, `hid_back_outcome_t`, `hid_back_context_t`, `hid_stick_nav_t`, `hid_focus_item_t`, `hid_focus_move_kind_t`, `hid_focus_move_t`.
* **Funções puras (host-testáveis):** `hid_resolve_back_action()`, `hid_focus_sort_items()`, `hid_focus_step()`, `hid_stick_nav_reset()`, `hid_stick_nav_step()`, `hid_kbd_parse_report()`, `hid_kbd_parse_chars()`, `hid_mouse_parse_report()`, `hid_gamepad_parse_report()`.

### 1.6 `screen_power` — [screen_power.h](../../../../components/core/include/screen_power.h)
* **Constantes:** `SCREEN_POWER_DEFAULT_TIMEOUT_MS = 30000U`, `SCREEN_POWER_DIM_LEAD_MS = 10000U`, `SCREEN_POWER_DIM_SHORT_LEAD_MS = 5000U`, `SCREEN_POWER_DIM_BRIGHTNESS_PCT = 15U`, `SCREEN_POWER_DEEP_SLEEP_DELAY_MS = 10000U`.
* **Enums/Structs:** `screen_sleep_mode_t` (`NONE`, `LIGHT`, `DEEP`), `screen_power_action_t` (`ON`, `DIM`, `OFF`, `LIGHT_SLEEP`, `DEEP_SLEEP`), `screen_power_input_t`, `screen_power_output_t`.
* **Funções puras:** `screen_power_evaluate(...)` (legado), `screen_power_step(const screen_power_input_t *in, screen_power_output_t *out)`.

### 1.6b `power_guard` — [power_guard.h](../../../../components/core/include/power_guard.h)
* **Constantes:** `POWER_GUARD_MIN_PRESENT_VBAT_V = 2.00f`, `POWER_GUARD_BAT_WARN_ENTER_V = 3.45f`, `POWER_GUARD_BAT_WARN_EXIT_V = 3.55f`, `POWER_GUARD_BAT_CRIT_V = 3.30f`, `POWER_GUARD_BAT_BRIGHTNESS_CAP = 40U`, `POWER_GUARD_TEMP_WARN_ENTER_C = 65.0f`, `POWER_GUARD_TEMP_WARN_EXIT_C = 60.0f`, `POWER_GUARD_TEMP_CRIT_C = 75.0f`, `POWER_GUARD_TEMP_BRIGHTNESS_CAP = 50U`, `POWER_GUARD_CRIT_DEBOUNCE_MS = 10000U`.
* **Enums/Structs:** `power_guard_shutdown_reason_t` (`NONE`, `LOW_BATTERY`, `OVER_TEMP`), `power_guard_state_t`, `power_guard_input_t`, `power_guard_output_t`.
* **Funções puras (host-testáveis):** `power_guard_init()`, `power_guard_step()`.
* **Notas:** Ignora proteção de bateria quando `battery_voltage_v < 2.0 V` (USB-only) ou `battery_charging == true`; proteção térmica permanece ativa mesmo em carga (LiPo 802040 2 fios não possui NTC). Ambos os cortes de Deep Sleep respeitam debounce de `10 s` (imune a wraparound `uint32_t`) e são suprimidos durante `ota_busy`. `max_brightness_pct` é aplicado em tempo de execução sem sobrescrever o brilho salvo em NVS.

### 1.6b `power_telemetry` — [power_telemetry.h](../../../../components/core/include/power_telemetry.h)
* **Enums/Structs:** `power_telemetry_board_t` (`S3`, `C6`), `power_telemetry_profile_t`, `power_telemetry_sample_t`, `power_telemetry_env_t`, `power_telemetry_report_t`, `power_telemetry_t`.
* **Funções puras (host-testáveis):** `power_telemetry_get_profile()`, `power_telemetry_init()`, `power_telemetry_accumulate()`, `power_telemetry_record_light_sleep()`, `power_telemetry_snapshot()`, `power_telemetry_csv_header()`, `power_telemetry_format_csv_row()`, `power_telemetry_format_log_line()`.
* **Notas:** Perfis calibrados para ESP32-C6 (`cpu=28 mA`, `sleep=1.8 mA`, `wifi_sta=42 mA`, `wifi_ap=85 mA`, `ble=18 mA`, `lcd=8+38 mA`) e ESP32-S3 (`cpu=55 mA`, `sleep=3.0 mA`, `wifi_sta=52 mA`, `wifi_ap=98 mA`, `ble=22 mA`, `lcd=8+38 mA`). Calcula `mV/h` real somente com bateria presente, `vbat >= 2.0 V`, fora de carga e `>= 60 s` desde a âncora. Usa `ui_status_bar_voltage_to_pct()` (curva LiPo 9 pontos).

### 1.7 `auto_rotate` — [auto_rotate.h](../../../../components/core/include/auto_rotate.h)
* **Constantes:** `AUTO_ROTATE_FLAT_Z_G = 0.80f`, `AUTO_ROTATE_MIN_AXIS_G = 0.55f`, `AUTO_ROTATE_HYST_RATIO = 1.45f`, `AUTO_ROTATE_MIN_MAG_SQ = 0.55f`, `AUTO_ROTATE_MAX_MAG_SQ = 1.55f`, `AUTO_ROTATE_DEFAULT_DEBOUNCE_MS = 500U`.
* **Struct:** `auto_rotate_state_t`.
* **Funções puras (host-testáveis):** `auto_rotate_init()`, `auto_rotate_reset()`, `auto_rotate_step()`.

---

## 2. Camada de Serviços Sob Demanda

### 2.1 `ble_service` — [ble_service.h](../../../../components/services/bluetooth/include/ble_service.h)
* **Constantes:** `BLE_SERVICE_MAX_NAME_LEN = 32`, `BLE_SERVICE_MAX_DEVICES = 24`, `BLE_HID_MAX_CONNECTIONS = 2`.
* **Enums/Structs:** `ble_hid_type_t`, `ble_service_device_t`, `ble_service_callbacks_t`, `ble_phone_callbacks_t`, `ble_obd_config_t`, `ble_hid_mouse_state_t`, `ble_peer_addr_t`, `ble_hid_mouse_config_t`, `ble_service_ops_t`.
* **Refcount e controle:** `ble_service_acquire()`, `ble_service_release()`, `ble_service_get_refcount()`, `ble_service_is_active()`, `ble_service_tick()`.
* **Scan / conexão:** `ble_service_register_callbacks()`, `ble_service_set_scan_callbacks()`, `ble_service_start_scan()`, `ble_service_stop_scan()`, `ble_service_connect_mac()`, `ble_service_disconnect()`, `ble_service_is_scanning()`, `ble_service_is_connected()`, `ble_service_get_discovered_devices()`, `ble_service_get_last_connected_mac()`.
* **HID Host (HOGP):** `ble_service_connect_hid()`, `ble_service_disconnect_hid()`, `ble_service_get_connected_hid_count()`, `ble_service_is_mouse_connected()`, `ble_service_is_mac_connected()`, `ble_service_get_paired_hids()`, `ble_service_forget_paired_hid()`, `ble_service_set_auto_reconnect()`, `ble_service_get_auto_reconnect()`, `ble_service_boot_auto_reconnect()`.
* **Servidor GATT `0xFF50` (Android):** `ble_wake_result_t` (`BLE_WAKE_FAILED`, `BLE_WAKE_SENT_GATT`, `BLE_WAKE_ADVERTISING`), `ble_service_register_phone_callbacks()`, `ble_service_set_phone_server_enabled()`, `ble_service_is_phone_server_enabled()`, `ble_service_is_phone_connected()`, `ble_service_notify_phone_obd()`, `ble_service_set_phone_wifi_session()` (publica `MODE,SSID,PIN` ou `IDLE` em `0xFF55`), `ble_service_trigger_phone_app_wake_ex()`, `ble_service_trigger_phone_app_wake()`.
* **Cliente GATT OBD2:** `ble_service_obd_start()`, `ble_service_obd_stop()`, `ble_service_obd_is_active()`, `ble_service_obd_is_connected()`, `ble_service_obd_is_ready()`, `ble_service_obd_write()`, `ble_service_pause_scan_for_wifi()`, `ble_service_resume_scan_after_wifi()`.
* **Modo exclusivo HID Peripheral Mouse (Trackpad):** `ble_service_hid_mouse_start()`, `ble_service_hid_mouse_stop()`, `ble_service_hid_mouse_is_active()`, `ble_service_hid_mouse_get_state()`, `ble_service_hid_mouse_send()`, `ble_service_hid_mouse_pair_new()`, `ble_service_hid_mouse_forget_peers()`, `ble_service_is_advertising()`.
* **Helpers puros e teste/mock:** `ble_service_is_obd_device_name()`, `ble_service_calc_reconnect_delay_ms()`, `ble_service_format_wake_payload()`, `ble_service_build_wake_svc_data()`, `ble_service_parse_time_payload()`, `ble_service_format_static_random_addr()`, `ble_service_set_ops()`, `ble_service_reset_for_test()`, `ble_service_inject_mock_hid_report()`, `ble_service_mock_set_hid_connected()`, `ble_service_mock_phone_connect()`, `ble_service_mock_inject_phone_gps()`, `ble_service_mock_inject_phone_time()`, `ble_service_mock_set_hid_mouse_state()`, `ble_service_set_hid_mouse_send_hook()`.

### 2.2 `wifi_service` — [wifi_service.h](../../../../components/services/wifi/include/wifi_service.h)
* **Constantes:** `WIFI_SERVICE_MAX_SCAN_RESULTS = 16`.
* **Structs:** `wifi_scan_ap_t` (`ssid[33]`, `rssi`, `is_open`), `wifi_service_ops_t` (inclui `scan_aps`), `wifi_time_sync_cb_t`.
* **Refcount:** `wifi_service_acquire()`, `wifi_service_release()`, `wifi_service_get_refcount()`, `wifi_service_is_active()`.
* **STA / Scan / Teste:** `wifi_service_connect()`, `wifi_service_connect_known_networks()` (tenta primeiro NVS, depois fallback `system_config.h` sem duplicar SSIDs), `wifi_service_test_connect()` (testa e sempre desconecta), `wifi_service_scan()` (no PC retorna 2 redes mock: `Casa_5G` e `Cafe_Livre`), `wifi_service_disconnect()`, `wifi_service_is_connected()`.
* **SoftAP & MAC:** `wifi_service_start_softap()`, `wifi_service_stop_softap()`, `wifi_service_is_softap_active()`, `wifi_service_get_mac()`.
* **Sincronização de relógio (BLE + SNTP):** `wifi_service_register_time_sync_cb()`, `wifi_service_unregister_time_sync_cb()`, `wifi_service_notify_ble_time_synced()`, `wifi_service_is_ble_time_synced()`, `wifi_service_is_time_synced()`, `wifi_service_start_sntp_fallback()`, `wifi_service_stop_sntp_fallback()`, `wifi_service_request_sntp_sync_now()` (dispara SNTP imediato mesmo se já sincronizado; retorna `false` se SoftAP ou task SNTP já estiver ativa).
* **Hooks de teste:** `wifi_service_set_ops()`, `wifi_service_reset_for_test()`.
* **Notas:** Scan e STA são bloqueados quando o SoftAP está ativo.

### 2.3 `phone_sync` — [phone_sync.h](../../../../components/services/phone_sync/include/phone_sync.h)
* **Constantes:** `PHONE_GPS_MIN_DT_MS = 200`, `PHONE_GPS_MAX_GAP_MS = 15000`, `PHONE_GPS_TIMEOUT_MS = 12000`, `PHONE_GPS_MAX_VALID_KMH = 300.0f`.
* **Enums/Structs:** `phone_gps_status_t` (`DISCONNECTED`, `CONNECTED_NO_FIX`, `VALID`), `phone_sync_telemetry_provider_t`, `phone_sync_observer_t`.
* **Funções públicas:** `phone_sync_register_observer()`, `phone_sync_acquire()`, `phone_sync_release()`, `phone_sync_get_refcount()`, `phone_sync_is_active()`, `phone_sync_boot_init()`, `phone_sync_set_boot_enabled()`, `phone_sync_get_boot_enabled()`, `phone_sync_is_connected()`, `phone_sync_on_connection_changed()`, `phone_sync_on_time_sync()`, `phone_sync_on_gps_payload()`, `phone_sync_get_gps_status()`, `phone_sync_get_gps_status_now()`, `phone_sync_get_speed()`, `phone_sync_get_speed_now()`, `phone_sync_get_speed_limit()`, `phone_sync_get_speed_limit_now()`, `phone_sync_get_coords()`, `phone_sync_register_telemetry_provider()`, `phone_sync_notify_obd()`, `phone_sync_format_wifi_session_payload()`, `phone_sync_set_wifi_session()`, `phone_sync_clear_wifi_session()`, `phone_sync_trigger_wake_ex()`, `phone_sync_trigger_wake()`, `phone_sync_reset_for_test()`.

### 2.4 `storage_service` — [storage_service.h](../../../../components/services/storage_service/include/storage_service.h)
* **Constante:** `STORAGE_SERVICE_MIN_VALID_EPOCH = 1767225600U` (`2026-01-01 00:00:00 UTC`).
* **Structs:** `storage_service_ops_t`.
* **Funções públicas:** `storage_service_set_ops()`, `storage_service_sdcard_init()`, `storage_service_sdcard_format()`, `storage_service_sdcard_is_mounted()`, `storage_service_sdcard_get_size()`, `storage_service_sdcard_get_free_bytes()`, `storage_service_sdcard_get_mount_point()`, `storage_service_sdcard_lock(uint32_t timeout_ms)`, `storage_service_sdcard_unlock()`, `storage_service_parse_log_filename_epoch()`, `storage_service_select_restore_epoch()`, `storage_service_restore_offline_clock()`.
* **Notas:** `storage_service_sdcard_lock()` usa mutex recursivo; obrigatório ao acessar `/sdcard` entre tasks (`obd_logger`, upload, UI).

### 2.4b `sd_log_service` — [sd_log_service.h](../../../../components/services/storage_service/include/sd_log_service.h)
* **Constantes:** `SD_LOG_DIR_NAME = "logs"`, `SD_LOG_FILENAME_MAX = 64U`, `SD_LOG_MAX_FILE_BYTES = 524288U`, `SD_LOG_MAX_TOTAL_BYTES = 10485760U`, `SD_LOG_MIN_FREE_BYTES = 10485760U`, `SD_LOG_FLUSH_INTERVAL_MS = 5000U`, `SD_LOG_RING_SIZE_S3 = 16384U`, `SD_LOG_RING_SIZE_C6 = 8192U`.
* **Structs/Callbacks:** `sd_log_file_info_t`, `sd_log_status_t`, `sd_log_mirror_sink_t`.
* **Funções puras (host-testáveis):** `sd_log_is_safe_filename()` (aceita `.log` e `.csv`), `sd_log_format_filename()`, `sd_log_format_power_filename()`, `sd_log_format_line_prefix()`, `sd_log_strip_ansi()`, `sd_log_select_oldest_to_prune()`.
* **Ciclo de vida e gestão:** `sd_log_service_set_mirror_sink()`, `sd_log_service_boot_init()`, `sd_log_service_on_sd_ready()`, `sd_log_service_set_enabled()`, `sd_log_service_is_enabled()`, `sd_log_service_flush_now()`, `sd_log_service_notify_time_synced()`, `sd_log_service_append_power_csv()`, `sd_log_service_get_flush_time_ms()`, `sd_log_service_pause_for_format()`, `sd_log_service_resume_after_format()`, `sd_log_service_set_download_busy()`, `sd_log_service_get_status()`, `sd_log_service_list_files()`, `sd_log_service_clear_all()`, `sd_log_service_build_file_path()`.
* **Notas:** Único dono de `esp_log_set_vprintf()`; `ota_service` recebe logs brutos via `mirror_sink`. Mantém buffer estático separado (`1024 B`) para `power_*.csv`, gravado sob o mesmo mutex SD, protegendo ambos os arquivos ativos (`sys_*` e `power_*`) contra pruning e renomeando `power_boot_*.csv` após sync de hora. Ignora logs emitidos pela própria task `sd_log_flush` para evitar recursão infinita.

### 2.5 `system_config_storage` — [system_config_storage.h](../../../../components/services/storage_service/include/system_config_storage.h)
* **Constantes:** `SYSTEM_CONFIG_MAX_PAIRED_HIDS = 4`, `SYSTEM_CONFIG_HID_NAME_LEN = 32`, `SYSTEM_CONFIG_MAX_WIFI_NETWORKS = 4`, `SYSTEM_CONFIG_WIFI_SSID_LEN = 33`, `SYSTEM_CONFIG_WIFI_PASS_LEN = 65`.
* **Structs:** `system_paired_hid_t`, `system_wifi_network_t`.
* **Funções públicas:**
  * Validação pura: `system_config_is_valid_rotation()`, `system_config_clamp_brightness()`, `system_config_is_valid_screen_timeout_s()`, `system_config_is_valid_sleep_mode()`.
  * Rotação/brilho/tema/tela/sleep/status bar/flags/relógio: `system_config_load/save_rotation()`, `system_config_load/save_auto_rotation()`, `system_config_load/save_brightness()`, `system_config_load/save_theme()` (chave `"ui_theme"`), `system_config_load/save_screen_timeout_s()`, `system_config_load/save_pre_dim()`, `system_config_load/save_sleep_mode()`, `system_config_load/save_status_bat_pct()`, `system_config_load/save_status_hide_inactive()`, `system_config_load/save_hid_auto_reconnect()`, `system_config_load/save_phone_sync_boot()`, `system_config_load/save_sd_log_enabled()` (chave `"sd_log_en"`), `system_config_next_sd_log_boot_seq()` (chave `"sd_log_seq"`), `system_config_load/save/clear_softap_pass()` (chave `"ap_pass"`, 8..63 chars), `system_config_load/save_last_epoch()` (chave `"last_ts"`, ignora regressões e deltas `< 60 s`).
  * HIDs pareados (até 4, FIFO na evição): `system_config_load_paired_hids()`, `system_config_upsert_paired_hid()`, `system_config_remove_paired_hid()`, `system_config_clear_paired_hids()`.
  * Redes Wi-Fi (até 4, FIFO na evição, senha máx. 63 chars, `NULL`/`""` = aberta): `system_config_load_wifi_networks()`, `system_config_upsert_wifi_network()`, `system_config_remove_wifi_network()`, `system_config_clear_wifi_networks()`.
* **Loader local:** [system_config_loader.h](../../../../components/services/storage_service/include/system_config_loader.h) (inclui `system_config.h` se existir ou `system_config.h.example`).

### 2.6 `ota_service` — [ota_service.h](../../../../components/services/ota_service/include/ota_service.h)
* **Constantes:** `OTA_EXPECTED_PROJECT_NAME = "esp32s3_system"`, `OTA_EXPECTED_CHIP_ID` (`0x0009` S3 / `0x000D` C6), `OTA_SOFTAP_IP = "192.168.4.1"`, `OTA_PIN_LEN = 6`, `OTA_WPA2_PASS_LEN = 8`, `OTA_MAX_PIN_ATTEMPTS = 5`, `OTA_INACTIVITY_TIMEOUT_MS = 300000U`, `OTA_MIN_BATTERY_VOLTAGE_V = 3.5f`, `OTA_REBOOT_DELAY_MS = 2000U`, `OTA_IMG_HEADER_MIN_LEN = 288U`, `OTA_LOG_RING_DEFAULT_SIZE = 16384U`.
* **Enums/Structs:** `ota_state_t` (inclui `OTA_STATE_SD_LOGS_ACTIVE`), `ota_image_check_result_t`, `ota_session_creds_t`, `ota_status_t`, `ota_service_ops_t`, `ota_log_ring_t`.
* **Funções puras e ring buffer:** `ota_service_generate_credentials()`, `ota_service_generate_session_credentials()`, `ota_service_rotate_softap_password()`, `ota_service_pin_equals_const_time()`, `ota_service_validate_image_header()`, `ota_service_check_battery_ok()`, `ota_service_is_session_expired()`, `ota_log_ring_init()`, `ota_log_ring_deinit()`, `ota_log_ring_write()`, `ota_log_ring_read()`.
* **Ciclo de vida e HTTP/upload:** `ota_service_set_ops()`, `ota_service_start_ota()`, `ota_service_stop_ota()`, `ota_service_start_log_session()`, `ota_service_stop_log_session()`, `ota_service_start_sd_log_session()`, `ota_service_stop_sd_log_session()`, `ota_service_boot_prepare_log_capture()`, `ota_service_boot_start_pending_log_server()`, `ota_service_tick()`, `ota_service_get_status()`, `ota_service_is_busy()`, `ota_service_is_log_active()`, `ota_service_is_sd_log_session_active()`, `ota_service_verify_pin_attempt()`, `ota_service_handle_upload_begin()`, `ota_service_handle_upload_chunk()`, `ota_service_handle_upload_finish()`, `ota_service_handle_upload_abort()`.
* **Notas:** Senha WPA2 do SoftAP é gerada 1× e salva em NVS (`ap_pass`), enquanto o PIN de 6 dígitos muda a cada sessão e é publicado via `phone_sync` em GATT `0xFF55` (liberado ao entrar em `UPLOADING` ou encerrar sessão). Encerramento do `httpd` após 5 falhas de PIN é adiado para `ota_service_tick()` para evitar deadlock na task do servidor HTTP. Endpoints SD Logs: `GET /sdlogs`, `GET /sdlogs/list`, `GET /sdlogs/file?name=`, `POST /sdlogs/clear`, `POST /sdlogs/stop`.

### 2.6b `ota_github` — [ota_github.h](../../../../components/services/ota_service/include/ota_github.h)
* **Constantes:** `OTA_GITHUB_REPO = "victorhrvs/Esp32-System"`, `OTA_GITHUB_URL_LATEST`, `OTA_GITHUB_URL_RELEASES` (`per_page=5`), `OTA_GITHUB_ASSET_PREFIX` (`esp32-s3-touch-lcd-1.47-` / `esp32-c6-touch-lcd-1.47-`), `OTA_GITHUB_ASSET_SUFFIX = "-ota.bin"`.
* **Enums/Structs:** `ota_gh_state_t` (`IDLE`, `CONNECTING_WIFI`, `CHECKING`, `READY`, `DOWNLOADING`, `SUCCESS`, `NO_WIFI`, `ERROR`), `ota_gh_release_t` (`tag_name`, `asset_name`, `download_url`, `asset_size`, `is_prerelease`), `ota_gh_status_t`, `ota_gh_json_parser_t` (streaming `O(1)` RAM, zero heap).
* **Funções puras (host-testáveis):** `ota_github_compare_versions()`, `ota_gh_parser_init()`, `ota_gh_parser_feed()`, `ota_gh_parser_get_result()`, `ota_github_parse_release_json()`.
* **Ciclo de vida:** `ota_github_start_check(bool include_prerelease)`, `ota_github_start_install()`, `ota_github_stop()`, `ota_github_tick(uint32_t now_ms)`, `ota_github_get_status()`, `ota_github_is_busy()`.
* **Hooks PC Simulator / testes:** `ota_github_sim_set_no_wifi()`, `ota_github_sim_set_current_version()`, `ota_github_sim_abort_download()`.
* **Notas:** Checa bateria via `ota_service_check_battery_ok()` **antes** de `wifi_service_acquire()` (conflito `ADC2_CH1 × Wi-Fi` no S3). Segue redirects HTTPS (`301/302/303/307/308`) com `buffer_size = 4096` / `buffer_size_tx = 2048` e `esp_crt_bundle_attach`. Valida header `288 B` (`chip_id`, `project_name`) antes de `esp_ota_begin()` e SHA-256 em `esp_ota_end()`.

### 2.6c `github_ota_screen` — [github_ota_screen.h](../../../../components/core/include/github_ota_screen.h)
* **Structs:** `github_ota_screen_callbacks_t` (`on_open_wifi_config`).
* **Funções:** `github_ota_screen_init(lv_obj_t *parent, const github_ota_screen_callbacks_t *cbs)`, `github_ota_screen_deinit()`.

### 2.6d `sd_log_screen` — [sd_log_screen.h](../../../../components/core/include/sd_log_screen.h)
* **Funções:** `sd_log_screen_init(lv_obj_t *parent)`, `sd_log_screen_deinit()`.
* **Notas:** Sub-tela `SHELL_SUBSCREEN_SD_LOGS` (Config. Avançadas → `Logs no SD`). Switch persistente `Gravar logs no SD`, status ao vivo (`file_count`, `total_bytes`, `dropped_bytes`), iniciar/encerrar SoftAP `/sdlogs`, `Trocar senha Wi-Fi` e `Limpar logs do SD` (com `shell_ui_show_confirm`).

---

## 3. Camada HAL

### 3.1 `system_hal` — [system_hal.h](../../../../components/drivers/system_hal/include/system_hal.h)
* **Constante:** `SYSTEM_HAL_CHARGING_VBAT_THRESHOLD_V = 4.22f`.
* **Structs:** `system_hal_info_t` (`chip_name`, `cpu_freq_mhz`, `chip_temp_c`, `has_temp`, `ram_free/total_bytes`, `psram_free/total_bytes`, `flash_free/total_bytes`, `sd_mounted`, `sd_free/total_bytes`, `battery_voltage_v`, `has_battery`, `battery_charging`, `reset_reason_str[16]`), `system_hal_provider_fn_t`.
* **Funções públicas:** `system_hal_eval_battery_charging()`, `system_hal_reset_reason_to_str()`, `system_hal_init()`, `system_hal_set_provider()`, `system_hal_get_info()`, `system_hal_deinit()`.
* **Notas:** `bsp_battery_get_voltage()` faz média de `8` leituras ADC + filtro EMA (`alpha=0.25`, snap em degraus `> 0.35 V`) e mantém cache da última leitura válida por até `120 s` quando o `ADC2_CH1` do ESP32-S3 estiver ocupado pelo Wi-Fi (no ESP32-C6 usa `ADC1_CH0`, livre de conflito). Para pré-checagem crítica de OTA no S3, ainda prefira ler com Wi-Fi desligado.
