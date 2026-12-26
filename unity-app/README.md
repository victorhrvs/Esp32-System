# `unity-app` — Suíte de Testes Unitários (ESP32-S3)

Este projeto executa todos os testes unitários Unity dos componentes e aplicativos do sistema (`core`, `storage_service`, `bluetooth`, `wifi`, `system_hal` e `app_example`), sem exigir LCD JD9853, Touch AXS5106L ou cartão microSD conectados.

Para testar em bancada com um **ESP32-S3 SuperMini** antes de gravar a imagem final na **Waveshare ESP32-S3-Touch-LCD-1.47**, use o perfil dedicado [`sdkconfig.supermini`](./sdkconfig.supermini).

---

## 1. Pré-requisitos

Sempre carregue o ambiente do **ESP-IDF v6.1.1** no **PowerShell 5.1**:

```powershell
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
```

Para descobrir a porta serial da placa conectada:

```powershell
[System.IO.Ports.SerialPort]::GetPortNames()
```

> **Dica (modo bootloader no SuperMini):** se o flash não conectar automaticamente, segure `BOOT`, pressione e solte `RESET`, depois solte `BOOT`.

---

## 2. Rodar testes no ESP32-S3 SuperMini (`sdkconfig.supermini`)

O arquivo [`sdkconfig.supermini`](./sdkconfig.supermini) é autocontido e ajusta automaticamente os parâmetros que diferem da placa Waveshare:

- **Flash:** `4MB`, modo `DIO` @ `80 MHz` (`SINGLE_APP_LARGE`, partição `factory` de `1500K`).
- **PSRAM:** desabilitada (`# CONFIG_SPIRAM is not set`), evitando `octal_psram` crash em qualquer variante do SuperMini (FH4R2, FN4, FN8).
- **Console:** USB Serial/JTAG nativo do ESP32-S3.
- **Task WDT:** desabilitado para permitir o menu interativo Unity sem reinícios.

### 2.1. Compilar (em diretório isolado)

Usar `-B build_supermini` e `-D SDKCONFIG=build_supermini/sdkconfig` mantém o `build/` e o `sdkconfig` padrão da Waveshare intactos:

```powershell
cd unity-app
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.supermini build
```

### 2.2. Gravar e abrir monitor serial

Substitua `COMx` pela porta do seu SuperMini:

```powershell
idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -p COMx flash monitor
```

Ao iniciar, a placa abre diretamente o menu interativo Unity (compatível com o painel **Testing** da extensão ESP-IDF na IDE):

- `*` — executa todos os testes.
- `[core]`, `[bluetooth]`, `[wifi]`, `[storage_service]`, `[system_hal]`, `[app_example]` — executa apenas os testes da tag informada.
- Número do teste — executa um caso específico.
- `Ctrl + ]` — encerra o monitor serial.

### 2.3. Limpar build do SuperMini

Se alterar `sdkconfig.supermini` e quiser regenerar o `sdkconfig` do zero:

```powershell
Remove-Item -Recurse -Force build_supermini
```

---

## 3. Rodar pelo painel Testing da IDE ou `sdkconfig.defaults` (SuperMini 4 MB e Waveshare 16 MB)

O [`sdkconfig.defaults`](./sdkconfig.defaults) agora usa `4MB` Flash `DIO`, `SINGLE_APP_LARGE` e PSRAM desabilitada, portanto funciona diretamente tanto no **ESP32-S3 SuperMini (4 MB)** quanto na **Waveshare ESP32-S3-Touch-LCD-1.47 (16 MB)**.

### 3.1. Pelo painel Testing da IDE (botão ▶)

1. Feche qualquer aba aberta do **ESP-IDF Monitor** para liberar a porta serial.
2. Confirme `idf.port` na barra inferior da IDE (ou em `.vscode/settings.json`).
3. Abra o ícone **Testing** (frasco) na barra lateral e clique em **▶** no arquivo, no teste individual ou no topo da lista.

### 3.2. Pelo terminal (build padrão do `unity-app`)

```powershell
cd unity-app
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

No monitor serial, digite `*` e pressione Enter para rodar toda a suíte (ou informe uma tag como `[core]`).

---

## 4. Gerar e gravar a imagem principal (Waveshare ESP32-S3-Touch-LCD-1.47)

A imagem completa do sistema (Launcher, Shell UI, LCD JD9853, Touch AXS5106L, microSD, BLE/Wi-Fi sob demanda e apps) é compilada na **raiz do repositório**, e **não** dentro de `unity-app/`.

### Parâmetros da imagem principal (`../sdkconfig.defaults` e `../partitions.csv`)

- **Chip alvo:** `ESP32-S3R8` (`esp32s3`, 240 MHz)
- **Flash:** `16 MB`, modo `QIO` @ `80 MHz`
- **PSRAM:** `8 MB` **Octal (OPI)** @ `80 MHz`
- **Tabela de partições:** `ota_0` (`4M`) + `ota_1` (`4M`) com rollback + `coredump` (`64K` em `0x820000`)

> **Atenção:** não grave a imagem principal no ESP32-S3 SuperMini. Ela exige PSRAM Octal (OPI) e Flash de 16 MB; no SuperMini ocorrerá boot loop com `E octal_psram: PSRAM chip is not connected, or wrong PSRAM line mode`.

### 4.1. Build da imagem principal

Na raiz do projeto (`system/`):

```powershell
cd ..
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
idf.py set-target esp32s3
idf.py build
```

Os binários gerados ficam em `build/`:

| Arquivo | Função |
| :--- | :--- |
| `build/bootloader/bootloader.bin` | Bootloader 2º estágio |
| `build/partition_table/partition-table.bin` | Tabela de partições OTA (`16 MB`) |
| `build/ota_data_initial.bin` | Dados iniciais de seleção OTA |
| `build/esp32s3_system.bin` | Aplicação principal |

### 4.2. Gravar na placa Waveshare e monitorar

```powershell
idf.py -p COMx flash monitor
```

### 4.3. (Opcional) Gerar imagem única mesclada (`.bin`)

Para gravar a partir do offset `0x0` com uma ferramenta externa (ex.: `esptool` ou Flash Download Tool):

```powershell
idf.py merge-bin -o build/esp32s3_system_merged.bin
```

---

## 5. Troubleshooting rápido

| Sintoma | Causa provável | Solução |
| :--- | :--- | :--- |
| `E octal_psram: PSRAM chip is not connected` / boot loop | Imagem principal (Waveshare) gravada no SuperMini | No SuperMini, grave apenas o `unity-app` compilado com `sdkconfig.supermini` |
| `Core dump flash config is corrupted` no boot | Consequência do `abort()` em `mspi_init` (ou Flash < 16 MB) | Resolvido ao usar `sdkconfig.supermini` no SuperMini |
| Mudanças em `sdkconfig.supermini` não surtem efeito | `build_supermini/sdkconfig` já existente tem precedência | Apague `build_supermini/` e rode o `idf.py ... build` novamente |
| `Failed to connect to ESP32-S3` / timeout na `COMx` | Placa não entrou em modo download ou monitor aberto em outro terminal | Feche outros monitores e faça `BOOT` + `RESET` antes do flash |
