---
name: release-versioning
description: >-
  Governa o controle do numero de versao SemVer (vMAJOR.MINOR.PATCH[-prerelease]),
  decisao de incremento de versao, preparo de commits/tags, build isolada,
  empacotamento local (tools/release.ps1 e tools/release_tool.py), publicacao
  manual ou envio periodico/agendado de Releases no GitHub
  (victorhrvs/Esp32-System) e compatibilidade com o cliente OTA via GitHub
  (ota_github) para Waveshare ESP32-S3-Touch-LCD-1.47 e
  ESP32-C6-Touch-LCD-1.47. Use sempre que planejar, decidir o proximo numero de
  versao, configurar ou executar envio periodico de release, empacotar, validar
  ou publicar uma release, ou auditar tags Git e artefatos OTA/merged.
---

# Controle de Versão e Releases (S3 / C6)

Esta skill padroniza o versionamento **SemVer** e o ciclo completo de build, validação e publicação de releases unificadas no repositório **`victorhrvs/Esp32-System`** para as placas **Waveshare ESP32-S3-Touch-LCD-1.47** (`esp32s3`) e **Waveshare ESP32-C6-Touch-LCD-1.47** (`esp32c6`).

Para a matriz completa de decisão SemVer, tabela de artefatos por placa, cookbook de comandos PowerShell 5.1, procedimento de hotfix, troubleshooting e checklists, consulte [Referência de Versionamento, Comandos e Checklist](./references/versioning-and-release-checklist.md).

---

## 1. Fonte da Verdade da Versão (`PROJECT_VER` + Tags Git)

1. **Tag Git anotada é a única fonte da verdade:** o projeto **não** usa `version.txt`. Cada lançamento é identificado por uma tag anotada `vX.Y.Z` (ex.: `v1.0.0`, `v1.1.0-beta.1`).
2. **Injeção no firmware:** [tools/release.ps1](../../../tools/release.ps1) passa `-D "PROJECT_VER=$Version"` às builds isoladas (`build_release_s3/` e `build_release_c6/`), gravando a string exata em `esp_app_desc_t.version` (limite físico: **31 bytes UTF-8**).
3. **Release unificada S3 + C6:** ambas as placas compartilham o mesmo código-fonte, a mesma tag Git e a mesma página de Release no GitHub. Nunca publique tags divergentes por placa sem mudança explícita de arquitetura.
4. **Build de dev intocada:** `build/`, `build_c6/` e o `sdkconfig` da raiz nunca devem ser alterados pelo fluxo de release.

---

## 2. Regras de Controle do Número da Versão (SemVer)

Antes de propor o próximo número de versão, inspecione sempre a última tag (`git tag --list "v*" --sort=-v:refname`) e todos os commits desde ela (`git log <ultima_tag>..HEAD --oneline`):

| Incremento | Padrão | Quando usar | Exemplos no projeto |
| :--- | :--- | :--- | :--- |
| **`PATCH`** | `vX.Y.(Z+1)` | Correções e manutenção interna com compatibilidade total (OTA, NVS, partições, BLE) | `fix:`, `refactor:`, `perf:`, `docs:`, `test:`, `chore:` |
| **`MINOR`** | `vX.(Y+1).0` | Novas funcionalidades retrocompatíveis | `feat:` (novo app `app_*`, tema, tela, opção de configuração) |
| **`MAJOR`** | `v(X+1).0.0` | Quebra de compatibilidade (`feat!:` / `BREAKING CHANGE:`) | Alteração em `partitions*.csv` exigindo `-merged.bin` via USB, formato NVS/SD incompatível sem migração, quebra no protocolo BLE GATT AutoMonitor (`0xFF50..0xFF54`) |
| **Pré-lançamento** | `vX.Y.Z-alpha.N` / `-beta.N` / `-rc.N` | Testes de bancada/campo antes da estável | Detectado automaticamente como `prerelease` por [tools/release_tool.py](../../../tools/release_tool.py) |

### Regras invioláveis de versionamento

- **Nunca** reutilize, delete, sobrescreva ou mova uma tag `vX.Y.Z` já publicada. Para qualquer correção após publicar, incremente o `PATCH` (`vX.Y.(Z+1)`).
- Respeite o limite de **31 bytes UTF-8** em `esp_app_desc_t.version`.
- Sempre justifique o incremento proposto listando os commits desde a última tag.
- Não corte uma nova release sem mudanças relevantes nem sem confirmação explícita do usuário.

---

## 3. Fluxo Obrigatório de Release (6 Passos)

1. **Diagnóstico e proposta de versão:**
   - Liste a tag mais recente (`git tag --list "v*" --sort=-v:refname`), os commits pendentes (`git log <ultima_tag>..HEAD --oneline`) e o estado do repositório (`git status --short --ignore-submodules=dirty`).
   - Proponha o próximo número SemVer (`PATCH`/`MINOR`/`MAJOR`/pré-lançamento) e peça confirmação explícita ao usuário sobre **versão** e modo de publicação (**Draft** vs **publicada diretamente**).
2. **Árvore Git limpa na `master`:**
   - Commit de todas as alterações da release antes da tag.
   - **Nunca** faça stage de alterações internas do submódulo `other_projects/AutoMonitor` (o script usa `--ignore-submodules=dirty`).
3. **Build isolada e empacotamento local:**
   - Execute `.\tools\release.ps1 -Version vX.Y.Z` (use `-Clean` após alterações em `sdkconfig.*`, `partitions*.csv` ou versão do ESP-IDF).
   - `-AllowDirty` é permitido **apenas** para validação local — nunca para publicar uma release real.
   - Exija **zero warnings** nos arquivos do projeto e aprovação integral da suíte `unittest` em `tools/`.
4. **Auditoria de `dist\releases\vX.Y.Z\`:**
   - Confirme a presença exata dos **5 assets** de upload (`esp32-s3-touch-lcd-1.47-<ver>-ota.bin`, `esp32-s3-touch-lcd-1.47-<ver>-merged.bin`, `esp32-c6-touch-lcd-1.47-<ver>-ota.bin`, `esp32-c6-touch-lcd-1.47-<ver>-merged.bin` e `SHA256SUMS.txt`).
   - Revise `RELEASE_NOTES.md` (arquivo local, passado como descrição — **não** anexar como asset).
5. **Tag, push e publicação no GitHub:**
   - Em comando **separado** do `gh`, crie a tag anotada e envie `master` + tag:
     `git tag -a vX.Y.Z -m "Release vX.Y.Z"; if ($LASTEXITCODE -eq 0) { git push origin master }; if ($LASTEXITCODE -eq 0) { git push origin vX.Y.Z }`
   - Publique via plugin oficial do GitHub (`gh.cmd release create ... --notes-file ...`, sem `--draft` somente quando autorizado) ou via `.\tools\release.ps1 -Version vX.Y.Z -SkipBuild -SkipTests -Publish` (adicione `-NoDraft` apenas se autorizado).
6. **Verificação pós-publicação:**
   - Confirme os metadados publicados com `gh.cmd release view vX.Y.Z -R victorhrvs/Esp32-System --json tagName,name,isDraft,isPrerelease,url,assets`.
   - Verifique `isDraft`/`isPrerelease`, 5/5 assets com `state: "uploaded"`, tamanhos e digests SHA-256 compatíveis com `SHA256SUMS.txt`, e reporte a URL final ao usuário.

---

## 4. Travas de Segurança e Hardware (Não-Negociáveis)

- **Nunca** execute `idf.py set-target esp32c6` na raiz do repositório (corrompe o `sdkconfig` do ESP32-S3).
- `CONFIG_SYSTEM_HEADLESS_BENCH=y` é **proibido** em releases Waveshare S3/C6 (vaza senha WPA2 e PIN OTA no serial).
- `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` e `project_name == "esp32s3_system"` são **obrigatórios** em ambas as placas.
- Validação de `chip_id` e partição OTA é estrita: **S3 = `0x0009` / máx. `4 MB`**; **C6 = `0x000D` / máx. `3584 KB`**.
- Binários completos `-merged.bin` usam `esptool merge-bin` (v5.7.0) **sem** `--pad-to-size` e devem começar com magic byte `0xE9`.
- **Nunca** combine `git push` e `gh.cmd` na mesma linha de comando (regra do plugin GitHub) e **nunca** execute escritas no GitHub sem pedido explícito do usuário.

---

## 5. Fluxo de Envio Periódico de Releases (Cadência, Gates e Automação)

Quando executar um envio **periódico** (semanal/quinzenal, manual recorrente ou via `/schedule`), aplique obrigatoriamente estes gates antes de publicar:

1. **Gate anti-ruído (No-op):** corte uma nova release **apenas** se houver commits desde a última tag `v*` alterando arquivos que impactam firmware (`apps/`, `components/`, `main/`, `sdkconfig.defaults`, `sdkconfig.esp32c6`, `partitions.csv`, `partitions_esp32c6.csv`, `CMakeLists.txt`). Se não houver commits novos ou houver apenas docs/tooling, reporte *no-op* e encerre sem criar release vazia.
2. **Árvore suja (`git status --short --ignore-submodules=dirty`):** em execuções periódicas ou sem supervisão, **nunca** faça commit automático de alterações pendentes. Pare e reporte ao usuário os arquivos modificados para revisão.
3. **Sem Draft duplicado:** consulte `gh.cmd release list -R victorhrvs/Esp32-System --limit 10` e não crie outro rascunho se já existir um Draft aberto para a mesma versão-alvo.
4. **Gates de qualidade obrigatórios antes do empacotamento:**
   - `.\pc_simulator\run.ps1 -Rebuild -SmokeTest` (`SMOKE_TEST_OK`, zero warnings e zero leaks).
   - `.\tools\build_all.ps1` (ESP32-S3, ESP32-C6 e `unity-app` OK).
   - `.\tools\release.ps1 -Version vX.Y.Z` (suíte `unittest` em `tools/` OK e 5 assets válidos em `dist\releases\vX.Y.Z\`).
5. **Política segura de canal (integrada ao `ota_github`):**
   - **Padrão para envio periódico/agendado:** publicar como **`--draft`**. As placas ESP32-S3/C6 ignoram Drafts até revisão e promoção manual (`--draft=false`).
   - **Pré-lançamento periódico (`-beta.N` / `-rc.N` + `--prerelease`):** apenas quando explicitamente autorizado; fica visível somente para placas com o toggle **"Incluir pré-lançamentos"** ligado.
   - **Promoção para estável (`--draft=false`, sem `--prerelease`):** torna o firmware imediatamente visível em **Config. Avançadas → Atualizar via GitHub** (`/releases/latest`) para todas as placas.
6. **Contrato de compatibilidade com OTA via GitHub (`ota_github`):**
   - Repositório **`victorhrvs/Esp32-System`** deve permanecer **público**.
   - Nomes exatos dos assets OTA: `esp32-s3-touch-lcd-1.47-<tag>-ota.bin` e `esp32-c6-touch-lcd-1.47-<tag>-ota.bin`.
   - Tag SemVer válida com **≤ 31 bytes UTF-8** (comparável com `esp_app_desc_t.version`).
   - Após publicar/promover, valide o endpoint real da API (`/releases/latest` para estável ou `/releases?per_page=5` para pré-lançamento).
7. **Agendamento:** para automatizar a cadência (ex.: semanal ou quinzenal), recomende ou configure **`/schedule`** usando o template de prompt da [Referência](./references/versioning-and-release-checklist.md).

---

## Referências do Projeto

- [Referência de Versionamento, Comandos e Checklist](./references/versioning-and-release-checklist.md)
- [tools/release.ps1](../../../tools/release.ps1), [tools/release_tool.py](../../../tools/release_tool.py) e [tools/build_all.ps1](../../../tools/build_all.ps1)
- [components/services/ota_service/include/ota_github.h](../../../components/services/ota_service/include/ota_github.h)
- [tools/README.md](../../../tools/README.md) e [README.md](../../../README.md)
- [.github/release.yml](../../../.github/release.yml) e [ESP32C6.md](../../../ESP32C6.md)
