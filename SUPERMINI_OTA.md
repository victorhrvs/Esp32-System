# OTA A/B no ESP32-S3 SuperMini (Perfil Isolado de Bancada)

Este guia explica como testar o fluxo **real** de **OTA via servidor web local (`SoftAP WPA2 + PIN`)** e **streaming de logs Wi-Fi** em um **ESP32-S3 SuperMini (`ESP32-S3FH4R2`, 4 MB Flash, 2 MB PSRAM Quad)** antes de gravar o sistema na **Waveshare ESP32-S3-Touch-LCD-1.47**.

O perfil é **100% isolado** em `build_supermini/`, sem alterar o `build/` ou o `sdkconfig` padrão da Waveshare.

---

## 1. Arquivos do Perfil Isolado

| Arquivo | Função |
| :--- | :--- |
| [`partitions_supermini_ota.csv`](./partitions_supermini_ota.csv) | Tabela de partições OTA A/B para **4 MB Flash**: `ota_0` (`1984K`) + `ota_1` (`1984K`) |
| [`sdkconfig.supermini`](./sdkconfig.supermini) | `4MB` Flash `DIO`, PSRAM **Quad** 2 MB (`CONFIG_SPIRAM_IGNORE_NOTFOUND=y`), `-Os`, `CONFIG_SYSTEM_HEADLESS_BENCH=y` |
| [`main/Kconfig.projbuild`](./main/Kconfig.projbuild) | Define a flag `CONFIG_SYSTEM_HEADLESS_BENCH` (padrão `n` na Waveshare) |
| [`main/main.c`](./main/main.c) | Em modo bancada (`CONFIG_SYSTEM_HEADLESS_BENCH=y`), pula LCD/Touch/SD/Bateria, sobe o SoftAP OTA no boot, imprime credenciais no serial e controla o modo pelo botão `BOOT` (GPIO0) |
| [`tools/ota.ps1`](./tools/ota.ps1) | Flag `-SuperMini` compila em `build_supermini/` e valida limite `1984K` (`2031616` B) antes do upload |

> [!WARNING]
> **Segurança:** a impressão de `SSID`, `Senha WPA2` e `PIN` no monitor serial existe **somente** quando `CONFIG_SYSTEM_HEADLESS_BENCH=y` (perfil SuperMini sem tela). O serviço [`ota_service.c`](./components/services/ota_service/src/ota_service.c) e a imagem final da **Waveshare** nunca logam senha ou PIN no serial.

---

## 2. Pré-requisitos

No PowerShell 5.1, na **raiz do repositório**:

```powershell
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
```

Descubra a porta serial do SuperMini (ex.: `COM4`):

```powershell
[System.IO.Ports.SerialPort]::GetPortNames()
```

---

## 3. Passo 1 — Primeira gravação via USB no SuperMini

Compile e grave a imagem inicial de bancada (com a tabela OTA A/B de 4 MB) em `build_supermini/`:

```powershell
# Build isolado
idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.supermini build

# Flash + Monitor serial (substitua COM4 pela sua porta)
idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -p COM4 flash monitor
```

No boot, você verá no monitor serial:

1. A partição ativa inicial (`ota_0 @ 0x20000`) e a versão do firmware.
2. A confirmação de rollback (`OTA rollback cancelled (running=ota_0)`).
3. O banner com as credenciais efêmeras da sessão e o comando pronto para copiar:

```text
I (...) main: ================================================
I (...) main:  [SUPERMINI BENCH] OTA SoftAP READY (press BOOT to stop/restart)
I (...) main:  SSID  : ESP32-OTA-E140
I (...) main:  PASS  : ABCD2345
I (...) main:  PIN   : 123456
I (...) main:  URL   : http://192.168.4.1
I (...) main:  CLI   : .\tools\ota.ps1 -SuperMini -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"
I (...) main: ================================================
```

*(Deixe o monitor serial aberto para ver os estados e o progresso na placa — ou feche-o e acompanhe pelos logs Wi-Fi no Passo 2.)*

---

## 4. Passo 2 — Fazer OTA + Monitorar Logs Wi-Fi

Em **outro terminal PowerShell** na raiz do repositório, execute o comando exibido no serial (ou apenas `.\tools\ota.ps1 -SuperMini` para digitar interativamente):

```powershell
.\tools\ota.ps1 -SuperMini -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"
```

O que acontece automaticamente:

1. Compila `build_supermini\esp32s3_system.bin`.
2. Valida localmente o cabeçalho (`magic 0xE9`, `ESP32-S3`, `project_name == "esp32s3_system"`) e o limite de **`1984K` (`2031616` B)**.
3. Conecta o Wi-Fi do Windows ao SoftAP `ESP32-OTA-XXXX`.
4. Envia o firmware para `POST /ota` com `X-OTA-Pin` e `X-OTA-Keep-Log: 1`.
5. O SuperMini grava na partição inativa (**`ota_1`**), reinicia em ~2 s e sobe o servidor de logs **one-shot** com as mesmas credenciais.
6. O utilitário reconecta, exibe os logs desde o boot — confirmando **`Running partition: ota_1 @ 0x210000`** — e, ao apertar **`Ctrl+C`**, desliga o Wi-Fi da placa, apaga o perfil temporário do Windows e restaura sua rede anterior.

### Flags úteis no modo SuperMini

```powershell
# Apenas compilar o perfil SuperMini
.\tools\ota.ps1 -SuperMini -Build

# Apenas enviar o .bin já compilado (sem monitor Wi-Fi após reboot)
.\tools\ota.ps1 -SuperMini -Flash -Ssid "ESP32-OTA-E140" -Pass "ABCD2345" -Pin "123456"

# Conectar no SoftAP manualmente e rodar apenas o upload + monitor
.\tools\ota.ps1 -SuperMini -Flash -Monitor -NoWifiSwitch -Pin "123456"
```

---

## 5. Passo 3 — Testes rápidos de bancada

- **Botão `BOOT` (GPIO0):**
  - Em `READY`: para a sessão OTA e desliga o Wi-Fi.
  - Em `IDLE` / `EXPIRED` / `LOCKED` / `ERROR`: inicia nova sessão OTA com nova senha WPA2 e novo PIN (imprime novo banner no serial).
  - Em `LOG_ACTIVE`: encerra o servidor de logs Wi-Fi e abre nova sessão OTA.
  - Em `UPLOADING` / `SUCCESS`: **ignorado** (protege a escrita na Flash).
- **Lockout de PIN:** envie 5 tentativas erradas e confirme HTTP `423 Locked` + desligamento do SoftAP.
- **Timeout de inatividade:** aguarde 5 minutos sem upload e confirme transição para `EXPIRED`.
- **Navegador:** conecte manualmente no `ESP32-OTA-XXXX` e acesse `http://192.168.4.1` para testar a página HTML embutida.

---

## 6. Passo 4 — Limpeza e retorno para a Waveshare

Para apagar o build isolado do SuperMini:

```powershell
Remove-Item -Recurse -Force build_supermini
```

Para compilar ou fazer OTA na **Waveshare ESP32-S3-Touch-LCD-1.47** (16 MB Flash, 8 MB OPI PSRAM, UI completa com LCD/Touch), **não use** `-SuperMini`:

```powershell
# Build Waveshare
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1; idf.py build

# OTA Waveshare (usando build\esp32s3_system.bin e limite 4 MB)
.\tools\ota.ps1
```

---

## 7. Troubleshooting rápido

| Sintoma | Causa provável | Solução |
| :--- | :--- | :--- |
| `Arquivo .bin excede a particao OTA (> 2031616 B)` | Usou o `.bin` da Waveshare (`build\`) ou firmware cresceu acima de `1984K` | Use `-SuperMini` (aponta para `build_supermini\esp32s3_system.bin`, compilado com `-Os`) |
| `Failed to connect to ESP32-S3` no flash USB | Placa não entrou em modo download ou monitor serial aberto | Feche o monitor, segure `BOOT`, pressione `RESET`, solte `BOOT` e tente novamente |
| Sem banner no serial após gravar | `build_supermini/sdkconfig` desatualizado | Apague `build_supermini\` e recompile com `-D SDKCONFIG_DEFAULTS=sdkconfig.supermini` |
| `PSRAM` não aparece ou warning | Variante do SuperMini sem PSRAM | Normal — `CONFIG_SPIRAM_IGNORE_NOTFOUND=y` mantém o boot funcional |
| Quero rodar testes unitários no SuperMini | `unity-app` é projeto separado | Veja [`unity-app/README.md`](./unity-app/README.md) |
