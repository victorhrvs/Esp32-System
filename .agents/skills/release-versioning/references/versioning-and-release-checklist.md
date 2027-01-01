# Referência de Versionamento, Comandos e Checklist de Release

Complemento operacional da skill [release-versioning](../SKILL.md) para o repositório **`victorhrvs/Esp32-System`**.

---

## 1. Matriz Completa de Decisão SemVer

Use a **mudança de maior impacto** acumulada desde a última tag `vX.Y.Z`:

| Tipo de alteração desde a última tag | Incremento | Exemplo concreto no `Esp32-System` |
| :--- | :--- | :--- |
| Correção de bug sem alterar contratos | `PATCH` (`Z+1`) | Ajuste de timer LVGL no `app_clock`, correção de toque no `app_trackpad`, fix de leak/crash |
| Melhoria de performance / refactor interno | `PATCH` (`Z+1`) | Otimização de memória SRAM no C6, limpeza de warnings, reorganização interna |
| Documentação, skills, testes e tooling | `PATCH` (`Z+1`) | Atualização de `README.md`, `tools/*.py`, `unity-app/`, `.agents/skills/` |
| Nova feature retrocompatível | `MINOR` (`Y+1`, `Z=0`) | Novo aplicativo `apps/<app_id>/`, novo tema visual, nova tela em Configurações |
| Novo suporte de periférico/opção opcional | `MINOR` (`Y+1`, `Z=0`) | Nova opção de auto-rotação, novo indicador opcional no `app_obd2` |
| Mudança em `partitions.csv` / `partitions_esp32c6.csv` | `MAJOR` (`X+1`, `Y=0`, `Z=0`) | Exige regravação USB completa via `-merged.bin` (OTA simples não migra partições) |
| Schema NVS ou formato CSV/SD incompatível | `MAJOR` (`X+1`, `Y=0`, `Z=0`) | Quebra leitura de preferências ou logs antigos sem rotina de migração |
| Quebra de protocolo BLE GATT (`0xFF50..0xFF54`) | `MAJOR` (`X+1`, `Y=0`, `Z=0`) | Incompatibilidade com versão anterior do app Android AutoMonitor |
| Teste de bancada/campo antes de estabilizar | Sufixo `-alpha.N` / `-beta.N` / `-rc.N` | `v1.1.0-beta.1` → validado em campo → `v1.1.0` |

> [!TIP]
> Se houver apenas commits de documentação/tooling sem alteração de firmware, prefira **acumular** até o próximo fix/feature ou confirmar explicitamente com o usuário antes de gerar uma release `PATCH`.

---

## 2. Especificação de Artefatos e Limites por Placa

| Propriedade | Waveshare ESP32-S3-Touch-LCD-1.47 | Waveshare ESP32-C6-Touch-LCD-1.47 |
| :--- | :--- | :--- |
| **`board_id`** | `esp32-s3-touch-lcd-1.47` | `esp32-c6-touch-lcd-1.47` |
| **Target / `chip_id`** | `esp32s3` / `0x0009` | `esp32c6` / `0x000D` |
| **Flash / PSRAM** | `16MB` QIO / `8MB` OPI PSRAM | `8MB` DIO / sem PSRAM |
| **Limite da partição OTA** | `4194304 B` (`4 MB`) | `3670016 B` (`3584 KB`) |
| **Build dir isolado** | `build_release_s3/` | `build_release_c6/` |
| **`sdkconfig` base** | `sdkconfig.defaults` | `sdkconfig.esp32c6` |
| **Tabela de partições** | `partitions.csv` | `partitions_esp32c6.csv` |
| **Asset OTA (upload)** | `esp32-s3-touch-lcd-1.47-<ver>-ota.bin` | `esp32-c6-touch-lcd-1.47-<ver>-ota.bin` |
| **Asset Merged `0x0` (upload)** | `esp32-s3-touch-lcd-1.47-<ver>-merged.bin` | `esp32-c6-touch-lcd-1.47-<ver>-merged.bin` |

**Demais arquivos em `dist\releases\<ver>\`:**
- `SHA256SUMS.txt` *(upload — checksums SHA-256 dos 4 `.bin`, UTF-8 LF)*
- `RELEASE_NOTES.md` *(local apenas — usado em `--notes-file` ou colado na UI web; não anexar como asset)*

---

## 3. Cookbook de Comandos (PowerShell 5.1)

### 3.1 Inspecionar versão atual e commits desde a última tag

```powershell
$lastTag = git tag --list "v*" --sort=-v:refname | Select-Object -First 1
Write-Host "Ultima tag: $lastTag"
git log "$lastTag..HEAD" --oneline
git status --short --ignore-submodules=dirty
```

### 3.2 Validação local sem publicar (permite árvore suja)

```powershell
.\tools\release.ps1 -Version v1.1.0-beta.1 -AllowDirty
```

### 3.3 Empacotamento oficial (árvore Git limpa)

```powershell
# Incremental (usa build_release_s3/ e build_release_c6/ existentes)
.\tools\release.ps1 -Version v1.0.1

# Limpa (recomendado apos mudancas em sdkconfig.*, partitions*.csv ou ESP-IDF)
.\tools\release.ps1 -Version v1.1.0 -Clean
```

### 3.4 Criar tag anotada e enviar ao remoto (separado do `gh`!)

```powershell
git tag -a v1.0.1 -m "Release v1.0.1"; if ($LASTEXITCODE -eq 0) { git push origin master }; if ($LASTEXITCODE -eq 0) { git push origin v1.0.1 }
```

### 3.5 Publicar no GitHub via plugin `gh.cmd`

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"
$ver = "v1.0.1"

# Opcao A: Draft (rascunho seguro para revisao)
& $gh release create $ver `
  "dist\releases\$ver\esp32-s3-touch-lcd-1.47-$ver-ota.bin" `
  "dist\releases\$ver\esp32-s3-touch-lcd-1.47-$ver-merged.bin" `
  "dist\releases\$ver\esp32-c6-touch-lcd-1.47-$ver-ota.bin" `
  "dist\releases\$ver\esp32-c6-touch-lcd-1.47-$ver-merged.bin" `
  "dist\releases\$ver\SHA256SUMS.txt" `
  -R victorhrvs/Esp32-System --title $ver --notes-file "dist\releases\$ver\RELEASE_NOTES.md" --draft

# Opcao B: Publicada diretamente (somente com autorizacao explicita do usuario)
# Remova --draft (e adicione --prerelease se for -alpha/-beta/-rc).
```

Alternativa via script local (requer `gh` no `PATH` ou `$env:GITHUB_TOKEN`/`$env:GH_TOKEN`):

```powershell
# Cria tag, faz push e abre Draft
.\tools\release.ps1 -Version v1.0.1 -SkipBuild -SkipTests -Publish

# Publica diretamente (fora de Draft)
.\tools\release.ps1 -Version v1.0.1 -SkipBuild -SkipTests -Publish -NoDraft
```

### 3.6 Verificar release publicada

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"
& $gh release view v1.0.1 -R victorhrvs/Esp32-System --json tagName,name,isDraft,isPrerelease,url,assets
```

---

## 4. Envio Periódico, Agendamento (`/schedule`) e Validação OTA via GitHub

### 4.1 Verificar se há commits de firmware desde a última tag e checar Drafts

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"
$lastTag = git tag --list "v*" --sort=-v:refname | Select-Object -First 1
Write-Host "Ultima tag: $lastTag"

$fwFiles = git diff --name-only "$lastTag..HEAD" -- `
  apps/ components/ main/ sdkconfig.defaults sdkconfig.esp32c6 `
  partitions.csv partitions_esp32c6.csv CMakeLists.txt
if (-not $fwFiles) {
  Write-Host "NO-OP: nenhum arquivo de firmware alterado desde $lastTag."
} else {
  Write-Host "Arquivos de firmware alterados:"
  $fwFiles
  git log "$lastTag..HEAD" --oneline
}

# Separado do git: verifica releases recentes e Drafts abertos
```

Em comando **separado** do `git` (regra do plugin GitHub):

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"
& $gh release list -R victorhrvs/Esp32-System --limit 10 --json tagName,isDraft,isPrerelease,publishedAt
```

### 4.2 Sequência completa de gates antes do envio periódico

```powershell
# 1. Simulador PC + smoke test (zero warnings, zero leaks)
.\pc_simulator\run.ps1 -Rebuild -SmokeTest

# 2. Compilacao multi-target (ESP32-S3, ESP32-C6 e unity-app)
.\tools\build_all.ps1

# 3. Build isolada de release, testes em tools/ e empacotamento em dist\releases\<ver>\
.\tools\release.ps1 -Version vX.Y.Z
```

Em seguida, crie a tag anotada, envie `master` + tag em um comando separado e publique como **`--draft`** (seção 3.4 e 3.5).

### 4.3 Promover um Draft após revisão

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"
& $gh release edit vX.Y.Z -R victorhrvs/Esp32-System --draft=false
```

### 4.4 Validar endpoints reais consumidos pelo OTA via GitHub (`ota_github`)

```powershell
$gh = "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"

# Release estavel (endpoint consultado quando "Incluir pre-lancamentos" esta OFF)
& $gh api repos/victorhrvs/Esp32-System/releases/latest --jq '{tag_name,draft,prerelease,assets:[.assets[] | {name,size}]}'

# Pre-lancamentos (endpoint consultado quando "Incluir pre-lancamentos" esta ON)
& $gh api "repos/victorhrvs/Esp32-System/releases?per_page=5" --jq '[.[] | {tag_name,draft,prerelease,assets:[.assets[] | select(.name | endswith("-ota.bin")) | .name]}]'
```

Confirme que ambos `esp32-s3-touch-lcd-1.47-<tag>-ota.bin` e `esp32-c6-touch-lcd-1.47-<tag>-ota.bin` aparecem com tamanho > 0.

### 4.5 Template de prompt para `/schedule` (semanal ou quinzenal)

```text
Siga a skill release-versioning (secao Envio Periodico):
1. Verifique a ultima tag v* e se ha commits alterando firmware (apps/, components/, main/, sdkconfig.*, partitions*.csv, CMakeLists.txt). Se nao houver ou houver apenas docs/tooling, reporte no-op e pare.
2. Verifique git status --short --ignore-submodules=dirty. Se houver alteracoes nao commitadas, NAO faca commit automatico: pare e reporte os arquivos pendentes.
3. Proponha o proximo SemVer e verifique via gh.cmd release list se ja existe Draft aberto para essa versao (se existir, pare sem duplicar).
4. Execute .\pc_simulator\run.ps1 -Rebuild -SmokeTest, .\tools\build_all.ps1 e .\tools\release.ps1 -Version vX.Y.Z.
5. Crie a tag anotada, faca push de master + tag (separado do gh) e publique como --draft em victorhrvs/Esp32-System com os 5 assets e RELEASE_NOTES.md.
6. Valide o Draft com gh.cmd release view e reporte um resumo com a URL para eu revisar e promover.
```

---

## 5. Procedimento de Hotfix

Se um bug crítico for encontrado após a publicação de `vX.Y.Z`:

1. **Não** delete nem mova a tag `vX.Y.Z`.
2. Corrija o problema, adicione/execute testes pertinentes e commite na `master`.
3. Incremente o `PATCH` → `vX.Y.(Z+1)`.
4. Execute o fluxo completo (`release.ps1 -Version vX.Y.(Z+1)` → `git tag`/`push` → `gh.cmd release create` → `gh.cmd release view`).
5. Opcionalmente, adicione um aviso no corpo da release antiga no GitHub indicando a substituição por `vX.Y.(Z+1)`.

---

## 6. Marco Base do Histórico

| Versão | Commit | Data | Tipo | Observação |
| :--- | :--- | :--- | :--- | :--- |
| **`v1.0.0`** | `265b0bb` | `2026-12-31` | Estável | Release inicial unificada ESP32-S3 + ESP32-C6 (`ESP-IDF v6.1.1`) |

---

## 7. Troubleshooting Rápido

| Sintoma | Causa provável | Solução |
| :--- | :--- | :--- |
| Preflight acusa árvore suja listando apenas `other_projects/AutoMonitor` | Submódulo desatualizado/sujo | Confirme que [release_tool.py](../../../../tools/release_tool.py) usa `--ignore-submodules=dirty`; nunca faça stage do submódulo |
| `Versao embutida no .bin divergente` | Cache do CMake sem `-D PROJECT_VER` ou build reaproveitada de outra versão | Rode `.\tools\release.ps1 -Version vX.Y.Z -Clean` |
| `CONFIG_SYSTEM_HEADLESS_BENCH=y detectado` | Perfil SuperMini misturado na build de release | Remova o diretório de build e rode novamente com `-Clean` |
| `A tag local 'vX.Y.Z' ja existe e aponta para ...` | Tag já criada em outro commit | Se já foi publicada, incremente `PATCH`; nunca force-push de tag publicada |
| `gh` não encontrado no `PATH` | Plugin GitHub não foi invocado pelo launcher | Use `& "C:\Users\victo\.gemini\config\plugins\github\skills\github\scripts\gh.cmd"` |
| `HTTP 401` / não autenticado no `gh` | Sessão do plugin expirada | Peça ao usuário para reconectar em **Plugins → GitHub → Accounts** |

---

## 8. Checklists de Auditoria

### Pré-Release

- [ ] Última tag e commits desde ela analisados; há alteração real de firmware (não apenas docs/tooling, salvo pedido explícito).
- [ ] Número SemVer justificado (≤ 31 bytes UTF-8) e aprovado pelo usuário (ou Draft periódico sem duplicar Draft aberto).
- [ ] Modo de publicação confirmado (**Draft** padrão em envio periódico vs **pré-lançamento** vs **estável publicada**).
- [ ] Árvore Git limpa na `master` (sem `-AllowDirty` na publicação final; `other_projects/AutoMonitor` intocado; sem auto-commit em execução periódica).
- [ ] `.\pc_simulator\run.ps1 -Rebuild -SmokeTest` concluído com `SMOKE_TEST_OK`, zero warnings e zero leaks.
- [ ] `.\tools\build_all.ps1` concluído com sucesso para **ESP32-S3**, **ESP32-C6** e **`unity-app`**.
- [ ] `.\tools\release.ps1 -Version vX.Y.Z` concluído com `exit 0`, **19+/19+ testes OK** e **zero warnings** nos arquivos do projeto.
- [ ] `dist\releases\vX.Y.Z\` contém os 5 assets + `RELEASE_NOTES.md` com commit SHA, changelog e comandos corretos.
- [ ] `Get-FileHash -Algorithm SHA256` confere 100% com `SHA256SUMS.txt`.

### Pós-Release

- [ ] `master` e tag anotada `vX.Y.Z` presentes em `origin`.
- [ ] `gh.cmd release view vX.Y.Z -R victorhrvs/Esp32-System` confirma `isDraft`/`isPrerelease` esperados e **5/5 assets** com `state: "uploaded"`.
- [ ] Digests SHA-256 exibidos pelo GitHub coincidem com `SHA256SUMS.txt`.
- [ ] Se publicada/promovida (não Draft), endpoint real `repos/victorhrvs/Esp32-System/releases/latest` (ou `releases?per_page=5` para pré-lançamento) retorna ambos `esp32-s3-touch-lcd-1.47-<tag>-ota.bin` e `esp32-c6-touch-lcd-1.47-<tag>-ota.bin` para o cliente `ota_github`.
- [ ] URL oficial da Release reportada ao usuário.
