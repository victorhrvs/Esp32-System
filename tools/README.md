# OTA via Servidor Web Local & Logs Wi-Fi (`tools/`)

Este diretório contém o utilitário CLI de PC (`ota.ps1` / `ota_tool.py`) para compilar, validar, enviar firmware por **OTA local (SoftAP WPA2 + PIN)** e acompanhar os **logs `ESP_LOG` por Wi-Fi** sem usar cabo USB na **Waveshare ESP32-S3-Touch-LCD-1.47**.

---

## 1. Como funciona

1. Na placa, acesse **`System Info -> Configurações -> Atualização OTA`**.
   - Se houver um aplicativo aberto, ele é encerrado automaticamente para liberar RAM, tasks e rádios.
   - Se a bateria estiver abaixo de `3.50 V`, o início do OTA é bloqueado (se não houver leitura ADC, permite normalmente).
2. A tela exibe:
   - **SSID:** `ESP32-OTA-XXXX` (sufixo do MAC)
   - **Senha WPA2:** 8 caracteres aleatórios gerados por sessão (sem caracteres ambíguos `0/O/1/I`)
   - **PIN:** 6 dígitos aleatórios por sessão (`X-OTA-Pin`)
   - **Endereço:** `http://192.168.4.1`
   - **Expiração:** 5 minutos sem upload ativo
3. No PC, o utilitário [`ota.ps1`](./ota.ps1):
   - Compila `build\esp32s3_system.bin` via `idf.py build` (`-Build`).
   - Valida o `.bin` localmente antes de conectar (magic `0xE9`, chip `ESP32-S3`, `esp_app_desc_t`, `project_name == "esp32s3_system"`, tamanho `<= 4 MB` e SHA-256).
   - Conecta automaticamente no SoftAP via `netsh wlan` (ou pula com `-NoWifiSwitch`).
   - Envia o firmware para `POST /ota` com barra de progresso e `X-OTA-Keep-Log: 1` (quando `-Monitor` estiver ativo).
   - Aguarda o reboot (~2–6 s), reconecta no mesmo SoftAP (*one-shot*) e exibe os logs desde o boot (`GET /logs?since=<seq>`).
   - Ao sair (incluindo `Ctrl+C`), envia `POST /logs/stop` (desligando o Wi-Fi do ESP32-S3), apaga o perfil Wi-Fi temporário do Windows e restaura a rede Wi-Fi anterior.

> Em boots normais do sistema, **nenhum Wi-Fi e nenhum buffer de logs ficam alocados**.

---

## 2. Uso rápido no PowerShell

### Fluxo completo (Build + Flash OTA + Monitor Wi-Fi)

```powershell
.\tools\ota.ps1
```

O script vai solicitar `SSID`, `Senha WPA2` e `PIN` exibidos na tela do ESP32-S3.

Também é possível passar tudo por linha de comando:

```powershell
.\tools\ota.ps1 -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"
```

### Flags individuais (combináveis)

| Flag | Efeito |
| :--- | :--- |
| `-Build` | Executa apenas `idf.py build` na raiz |
| `-Flash` | Valida o `.bin` e envia via `POST /ota` |
| `-Monitor` | Acompanha os logs `ESP_LOG` por Wi-Fi (`GET /logs`) |
| `-SuperMini` | Usa perfil isolado `build_supermini/` (`sdkconfig.supermini`, limite OTA `1984K`) — veja [`SUPERMINI_OTA.md`](../SUPERMINI_OTA.md) |
| `-NoWifiSwitch` | Não mexe no Wi-Fi do Windows (use se já estiver conectado no SoftAP) |
| `-Bin <caminho>` | Caminho alternativo de `.bin` (padrão: `build\esp32s3_system.bin`) |
| `-HostIp <ip>` | IP do servidor (padrão: `192.168.4.1`) |
| `-Ssid <texto>` | SSID do SoftAP exibido na tela |
| `-Pass <texto>` | Senha WPA2 exibida na tela |
| `-Pin <6 dígitos>` | PIN exibido na tela |
| `-Port <COMx>` | Opcional: abre monitor serial USB em vez de logs Wi-Fi |

### Exemplos comuns

```powershell
# Apenas enviar um .bin já compilado (sem monitorar logs depois)
.\tools\ota.ps1 -Flash -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"

# Apenas compilar
.\tools\ota.ps1 -Build

# Apenas monitorar logs Wi-Fi (após abrir Configurações -> Logs Wi-Fi na tela)
.\tools\ota.ps1 -Monitor -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"

# Já conectado manualmente ao SoftAP pelo Windows
.\tools\ota.ps1 -Flash -Monitor -NoWifiSwitch -Pin "123456"

# Fazer OTA por Wi-Fi e acompanhar logs pela porta USB
.\tools\ota.ps1 -Flash -Monitor -Port COM4 -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"
```

---

## 3. Alternativa sem CLI (Navegador ou `curl`)

1. Conecte manualmente no Wi-Fi `ESP32-OTA-XXXX` com a senha da tela.
2. Abra `http://192.168.4.1` no navegador, informe o PIN de 6 dígitos, selecione `build\esp32s3_system.bin` e clique em **Enviar Firmware**.
   - Marque **"Manter Logs Wi-Fi após reiniciar"** caso queira capturar logs logo depois.

Ou via `curl`:

```powershell
curl.exe -X POST "http://192.168.4.1/ota" `
  -H "X-OTA-Pin: 123456" `
  -H "X-OTA-Keep-Log: 1" `
  --data-binary "@build\esp32s3_system.bin"
```

---

## 4. Modo manual `Logs Wi-Fi` (sem OTA)

Em **`System Info -> Configurações -> Logs Wi-Fi`**, você pode iniciar o servidor de logs a qualquer momento sem atualizar o firmware:

- A sessão continua rodando em **segundo plano** quando você volta da tela, permitindo navegar pelos apps normalmente enquanto acompanha os logs no PC com `.\tools\ota.ps1 -Monitor`.
- O rádio Wi-Fi é desligado automaticamente quando você:
  - Pressiona **`Ctrl+C`** no monitor do PC (`POST /logs/stop`), ou
  - Toca em **"Encerrar Logs Wi-Fi"** na tela do dispositivo, ou
  - Não conecta nenhum cliente por **5 minutos**.

---

## 5. Proteções de segurança implementadas

- **Zero Wi-Fi fora de uso:** rádio ligado sob demanda via `wifi_service_acquire()` / `wifi_service_release()`.
- **WPA2 obrigatório + credenciais efêmeras:** senha de 8 caracteres e PIN de 6 dígitos gerados aleatoriamente a cada sessão (nunca hardcoded).
- **Lockout contra força bruta:** 5 tentativas de PIN incorreto encerram o servidor/Wi-Fi e travam a sessão (`423 Locked`), exigindo reiniciar na tela.
- **Validação estrita do `.bin`:** rejeita arquivos curtos, tamanho acima da partição, magic != `0xE9`, chip != `ESP32-S3`, `esp_app_desc_t` inválido e `project_name != "esp32s3_system"` (impede gravar `unity-app` por engano).
- **Integridade e Rollback real:** SHA-256 conferido em `esp_ota_end()`, e `esp_ota_mark_app_valid_cancel_rollback()` só é chamado após display, touch, LVGL, `shell_ui` e `screen_power_task` subirem corretamente.
- **Proteção física durante gravação:** tela mantida acesa (`keep_screen_on`) e bloqueio de `< Voltar`, swipe direito e botão físico `BOOT` enquanto escreve na Flash.
- **Bateria mínima:** bloqueia iniciar OTA abaixo de `3.50 V`.
- **One-shot limpo:** o registro de logs pós-OTA é apagado da NVS logo no início do `app_main()`.
- **Nota:** o tráfego HTTP local dentro do SoftAP WPA2 não usa TLS adicional (segurança de transporte vem do WPA2-PSK efêmero + PIN por sessão).

---

## 6. Executar testes do utilitário de PC

Usa o próprio Python do venv do ESP-IDF (sem dependências extras):

```powershell
& "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe" -m unittest discover -s tools -p "test_*.py" -v
```

---

## 7. Troubleshooting rápido

| Sintoma | Causa provável | Solução |
| :--- | :--- | :--- |
| `Projeto invalido no .bin: 'esp32s3_unit_test'` | Selecionou o binário do `unity-app` | Use `build\esp32s3_system.bin` da raiz |
| `HTTP 401: PIN incorreto` | PIN digitado não bate com a tela | Confira o PIN de 6 dígitos na tela do ESP32-S3 |
| `HTTP 423: Sessao bloqueada` | 5 tentativas de PIN incorreto | Toque em **Reiniciar Sessão** na tela para gerar novas credenciais |
| `Bateria baixa (< 3.50V)` | Tensão abaixo do limite de segurança | Conecte o cabo USB ou carregue a bateria |
| `Falha ao conectar em 'ESP32-OTA-...'` | Placa desligada, timeout de 5 min ou sinal fraco | Reinicie a sessão OTA na tela e aproxime o PC |
| PC ficou sem internet após erro abrupto | Processo encerrado à força antes do `finally` | Delete o perfil `ESP32-OTA-XXXX` via `netsh wlan delete profile name="ESP32-OTA-XXXX"` e reconecte sua rede |

---

## 8. Empacotamento e Publicação de Releases (`release.ps1` / `release_tool.py`)

Gera pacotes unificados de release (SemVer `vX.Y.Z`) para **Waveshare ESP32-S3-Touch-LCD-1.47** (`esp32s3`) e **Waveshare ESP32-C6-Touch-LCD-1.47** (`esp32c6`) usando diretórios de build isolados (`build_release_s3/` e `build_release_c6/`), sem alterar `build/`, `build_c6/` ou o `sdkconfig` da raiz.

### Pré-requisitos

- Ambiente **ESP-IDF v6.1.1** instalado em `C:\Espressif\`.
- Árvore Git limpa (ignora estado sujo interno de submodulos via `--ignore-submodules=dirty`; use `-AllowDirty` apenas para empacotamento local de validação).
- Para publicação automática (`-Publish`): `gh` CLI autenticado **ou** variável de ambiente `GITHUB_TOKEN`/`GH_TOKEN`.

### Uso rápido

```powershell
# Empacotar localmente em dist\releases\v1.0.0\ (sem criar tag nem publicar)
.\tools\release.ps1 -Version v1.0.0

# Build limpa das duas placas + empacotamento local
.\tools\release.ps1 -Version v1.0.0 -Clean

# Empacotar permitindo árvore Git suja (validação local)
.\tools\release.ps1 -Version v1.0.0 -AllowDirty

# Criar tag Git, enviar para origin e abrir Draft no GitHub Releases
.\tools\release.ps1 -Version v1.0.0 -SkipBuild -SkipTests -Publish

# Publicar diretamente (sem rascunho)
.\tools\release.ps1 -Version v1.0.0 -SkipBuild -SkipTests -Publish -NoDraft
```

### Flags disponíveis

| Flag | Efeito |
| :--- | :--- |
| `-Version <vX.Y.Z>` | Obrigatório. Tag SemVer gravada em `esp_app_desc_t.version` via `-D PROJECT_VER` (pré-lançamento detectado em `-alpha`/`-beta`/`-rc`). |
| `-Clean` | Remove `build_release_s3/` e `build_release_c6/` antes de compilar. |
| `-SkipBuild` | Reaproveita builds existentes em `build_release_s3/` e `build_release_c6/`. |
| `-SkipTests` | Pula `unittest discover` em `tools/`. |
| `-AllowDirty` | Permite executar com alterações não commitadas no repositório. |
| `-Publish` | Cria/envia a tag anotada e cria a Release no GitHub como **Draft** por padrão. |
| `-NoDraft` | Com `-Publish`, publica imediatamente (fora de Draft). |
| `-PreRelease` | Com `-Publish`, força flag de pré-lançamento mesmo sem sufixo SemVer. |
| `-OutDir <caminho>` | Diretório alternativo de saída (padrão: `dist\releases\<versao>`). |

### Saída gerada em `dist\releases\<versao>\`

- `esp32-s3-touch-lcd-1.47-<versao>-ota.bin` *(upload)*
- `esp32-s3-touch-lcd-1.47-<versao>-merged.bin` *(upload)*
- `esp32-c6-touch-lcd-1.47-<versao>-ota.bin` *(upload)*
- `esp32-c6-touch-lcd-1.47-<versao>-merged.bin` *(upload)*
- `SHA256SUMS.txt` *(upload)*
- `RELEASE_NOTES.md` *(local — pronto para colar na interface web do GitHub ou usado por `-Publish`)*

### Publicação manual no GitHub

1. Abra `https://github.com/victorhrvs/Esp32-System/releases/new`.
2. Crie/selecione a tag `vX.Y.Z`, cole o conteúdo de `RELEASE_NOTES.md` na descrição.
3. Anexe os 5 arquivos de upload listados acima e salve como Draft ou publique.

### Checagens automáticas executadas

- `CONFIG_IDF_TARGET` correto em ambos os `sdkconfig`, `CONFIG_SYSTEM_HEADLESS_BENCH=y` desabilitado e `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` habilitado.
- Validação dos dois `.bin` OTA via `ota_tool.validate_firmware_bin()` (`chip_id 0x0009` vs `0x000D`, limites `4 MB` vs `3584 KB`, `project_name == "esp32s3_system"` e `version == -Version`).
- Geração dos binários completos `-merged.bin` em `0x0` com `esptool merge-bin` (compactos, sem `--pad-to-size`) e conferência do magic byte `0xE9`.

---

## 9. Auditoria de Concordância `maparadar.asc` × OpenStreetMap (`audit_speed_limits.py`)

Mede o índice real de concordância entre os radares do `AutoMonitor` (`other_projects/AutoMonitor/app/src/main/assets/maparadar.asc`) e os limites `maxspeed` do OpenStreetMap (padrão localizado para **Brasília `-15.7939, -47.8828`, raio `30 km`**, com cache automático em `dist\osm_brasilia_30km.json` e filtro apenas para vias trafegáveis), além de estimar o tamanho do futuro banco SQLite R-Tree offline.

```powershell
$py = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"

# Auditoria padrão: Brasília (raio 30 km) com cache automático em dist\osm_brasilia_30km.json
& $py .\tools\audit_speed_limits.py --out-md dist\audit_brasilia_30km.md --out-csv dist\audit_brasilia_30km.csv

# Outra região usando preset ou centro + raio em km
& $py .\tools\audit_speed_limits.py --preset curitiba --osm-cache dist\osm_curitiba.json --out-md dist\audit_curitiba.md --out-csv dist\audit_curitiba.csv
& $py .\tools\audit_speed_limits.py --center -23.561,-46.655 --radius-km 15 --osm-cache dist\osm_sp.json --out-md dist\audit_sp.md

# Apenas Radar Fixo usando um arquivo .osm.json já salvo (100% offline)
& $py .\tools\audit_speed_limits.py --types "Radar Fixo" --osm-json dist\osm_brasilia_30km.json
```

O relatório separa: **cobertura** (`maxspeed` explícito vs. sem tag vs. sem via), **concordância exata**, **divergência de risco (`OSM > Radar`)**, desempenho do **fallback CTB** nas vias sem `maxspeed`, **estimativa em MB** do SQLite R-Tree e links diretos no OSM para as maiores divergências.

---

## 10. Build Rápida e Paralela (`build_all.ps1`)

Compila **ESP32-S3** (`build/`), **ESP32-C6** (`build_c6/`) e **`unity-app`** (`unity-app/build/`) em paralelo usando `ninja` direto nas builds incrementais (pula o wrapper Python do `idf.py`). Quando S3 e C6 precisam reconfigurar (`-Reconfigure`), executa S3/Unity em paralelo e C6 na sequência para evitar corrida em `dependencies.lock`.

```powershell
# Incremental rápido dos 3 alvos em paralelo (ninja all)
.\tools\build_all.ps1

# Mais rápido no dia a dia: pula checagem de bootloader/partições (ninja app)
.\tools\build_all.ps1 -AppOnly

# Apenas um alvo ou combinação específica
.\tools\build_all.ps1 -C6 -AppOnly
.\tools\build_all.ps1 -S3 -C6

# Forçar reconfiguração via idf.py (ex.: após mudar CMakeLists.txt ou sdkconfig)
.\tools\build_all.ps1 -Reconfigure

# Compilar apenas um componente específico no unity-app
.\tools\build_all.ps1 -Unity -UnityComponents "phone_sync"
```

---

## 11. Logs no Cartão SD (`sd_logs.ps1` / `sd_logs.py`) e Cache Wi-Fi

Em **`Config. Avançadas -> Logs no SD`**, você pode ativar gravação contínua dos logs `ESP_LOG` (com prefixo `[HH:MM:SS]`, rotação `512 KB`, retenção `10 MB` em `/sdcard/logs/`) e iniciar o servidor Wi-Fi para download (`http://192.168.4.1/sdlogs`).

- A senha WPA2 do SoftAP (`ESP32-OTA-XXXX`) agora é **fixa por placa** (gerada 1× e salva na NVS), com opção **"Trocar senha Wi-Fi"** na tela `Logs no SD`.
- O **PIN de 6 dígitos** continua efêmero por sessão e também é exibido automaticamente na aba **Controle** do app Android **AutoMonitor** (via BLE GATT `0xFF55`).
- `ota.ps1` e `sd_logs.ps1` compartilham cache local de SSID/senha fora do Git em `%LOCALAPPDATA%\esp32-system\wifi_cache.json` (use `-ResetWifi` para trocar).

```powershell
# Baixar apenas arquivos novos/atualizados (usa senha Wi-Fi em cache)
.\tools\sd_logs.ps1

# Baixar todos, validar tamanho, limpar no SD e encerrar o SoftAP
.\tools\sd_logs.ps1 -All -Clear -StopSession -Pin "123456"

# Trocar senha em cache no PC
.\tools\sd_logs.ps1 -ResetWifi

# Analisar power_*.csv offline (arquivo ou pasta) sem conectar no Wi-Fi do ESP32
.\tools\sd_logs.ps1 -Analyze "sd_logs_downloads"
```

Quando **Logs no SD** está ativo, o firmware também grava `power_*.csv` em `/sdcard/logs/` (a cada 60 s e em eventos `boot`, `sleep_enter`/`sleep_wake`, `deep_sleep`, `app_change` e `chg_change`). O `sd_logs.py` baixa os `.csv` junto com os `.log` e exibe automaticamente o ranking de consumo por componente (`LCD/Backlight`, `CPU`, `Wi-Fi`, `BLE`, `IMU`, `SD`), o ranking por app e a descarga real (`mV/h` e `%/h`) sem carga.
