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
