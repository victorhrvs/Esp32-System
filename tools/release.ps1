param(
    [Parameter(Mandatory=$true)]
    [string]$Version,
    [switch]$Clean,
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$AllowDirty,
    [switch]$Publish,
    [switch]$NoDraft,
    [switch]$PreRelease,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$pyExe = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
$releaseToolPy = Join-Path $PSScriptRoot "release_tool.py"
$s3BuildDir = Join-Path $repoRoot "build_release_s3"
$c6BuildDir = Join-Path $repoRoot "build_release_c6"

if (-not (Test-Path $pyExe)) {
    throw "Python do ambiente ESP-IDF nao encontrado em: $pyExe"
}

if (-not $OutDir) {
    $OutDir = Join-Path $repoRoot ("dist\releases\" + $Version)
}

Write-Host "=== [1/5] Preflight da release ($Version) ===" -ForegroundColor Cyan
$preArgs = @($releaseToolPy, "preflight", "--repo-root", $repoRoot, "--version", $Version)
if ($AllowDirty) {
    $preArgs += "--allow-dirty"
}
& $pyExe @preArgs
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if (-not $SkipTests) {
    Write-Host "=== [2/5] Testes unitarios das ferramentas (tools/) ===" -ForegroundColor Cyan
    & $pyExe -m unittest discover -s (Join-Path $repoRoot "tools") -p "test_*.py" -v
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
} else {
    Write-Host "=== [2/5] Testes unitarios ignorados (-SkipTests) ===" -ForegroundColor Yellow
}

if (-not $SkipBuild) {
    Push-Location $repoRoot
    try {
        if ($Clean) {
            if (Test-Path $s3BuildDir) {
                Write-Host "Removendo $s3BuildDir..." -ForegroundColor Yellow
                Remove-Item -Recurse -Force $s3BuildDir
            }
            if (Test-Path $c6BuildDir) {
                Write-Host "Removendo $c6BuildDir..." -ForegroundColor Yellow
                Remove-Item -Recurse -Force $c6BuildDir
            }
        }

        . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1

        Write-Host "=== [3/5] Build isolada ESP32-S3 ($Version) ===" -ForegroundColor Cyan
        idf.py -B build_release_s3 -D IDF_TARGET=esp32s3 -D SDKCONFIG=build_release_s3/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.defaults -D "PROJECT_VER=$Version" build
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }

        Write-Host "=== [4/5] Build isolada ESP32-C6 ($Version) ===" -ForegroundColor Cyan
        idf.py -B build_release_c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build_release_c6/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.esp32c6 -D "PROJECT_VER=$Version" build
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }
    } finally {
        Pop-Location
    }
} else {
    Write-Host "=== [3/5] Build ESP32-S3 ignorada (-SkipBuild) ===" -ForegroundColor Yellow
    Write-Host "=== [4/5] Build ESP32-C6 ignorada (-SkipBuild) ===" -ForegroundColor Yellow
}

Write-Host "=== [5/5] Empacotamento e validacao de artefatos ===" -ForegroundColor Cyan
$pkgArgs = @(
    $releaseToolPy,
    "package",
    "--repo-root", $repoRoot,
    "--version", $Version,
    "--s3-build", $s3BuildDir,
    "--c6-build", $c6BuildDir,
    "--out-dir", $OutDir
)
& $pyExe @pkgArgs
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if ($Publish) {
    Write-Host "=== Publicando Release no GitHub ($Version) ===" -ForegroundColor Cyan
    $pubArgs = @(
        $releaseToolPy,
        "publish",
        "--repo-root", $repoRoot,
        "--version", $Version,
        "--out-dir", $OutDir
    )
    if ($NoDraft) {
        $pubArgs += "--no-draft"
    }
    if ($PreRelease) {
        $pubArgs += "--prerelease"
    }
    & $pyExe @pubArgs
    exit $LASTEXITCODE
}

Write-Host ""
Write-Host "Pacote local pronto em: $OutDir" -ForegroundColor Green
Write-Host "Arquivos para upload (5 assets):" -ForegroundColor Green
Write-Host "  - esp32-s3-touch-lcd-1.47-$Version-ota.bin"
Write-Host "  - esp32-s3-touch-lcd-1.47-$Version-merged.bin"
Write-Host "  - esp32-c6-touch-lcd-1.47-$Version-ota.bin"
Write-Host "  - esp32-c6-touch-lcd-1.47-$Version-merged.bin"
Write-Host "  - SHA256SUMS.txt"
Write-Host "Notas prontas para colar: $(Join-Path $OutDir 'RELEASE_NOTES.md')" -ForegroundColor Green
Write-Host "Proximos passos:" -ForegroundColor Cyan
Write-Host "  - Manual: https://github.com/victorhrvs/Esp32-System/releases/new"
Write-Host "  - Automatico (Draft): .\tools\release.ps1 -Version $Version -SkipBuild -SkipTests -Publish"
exit 0
