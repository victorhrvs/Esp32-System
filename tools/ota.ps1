param(
    [switch]$Build,
    [switch]$Flash,
    [switch]$Monitor,
    [switch]$SuperMini,
    [switch]$NoWifiSwitch,
    [string]$Bin = "",
    [string]$HostIp = "192.168.4.1",
    [string]$Ssid = "",
    [string]$Pass = "",
    [string]$Pin = "",
    [string]$Port = ""
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$pyExe = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
$toolPy = Join-Path $PSScriptRoot "ota_tool.py"

if (-not (Test-Path $pyExe)) {
    throw "Python do ambiente ESP-IDF nao encontrado em: $pyExe"
}

if (-not $Bin) {
    $Bin = if ($SuperMini) { "build_supermini\esp32s3_system.bin" } else { "build\esp32s3_system.bin" }
}
$maxOtaBytes = if ($SuperMini) { 2031616 } else { 4194304 }

if (-not $Build -and -not $Flash -and -not $Monitor) {
    $Build = $true
    $Flash = $true
    $Monitor = $true
}

if ($Build) {
    if ($SuperMini) {
        Write-Host "=== [1/3] Build do perfil SuperMini OTA (4 MB, headless bench) ===" -ForegroundColor Cyan
    } else {
        Write-Host "=== [1/3] Build do firmware principal (esp32s3_system) ===" -ForegroundColor Cyan
    }
    Push-Location $repoRoot
    try {
        . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
        if ($SuperMini) {
            idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.supermini build
        } else {
            idf.py build
        }
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }
    } finally {
        Pop-Location
    }
}

if (-not $Flash -and -not $Monitor) {
    exit 0
}

$pyArgs = @($toolPy, "--host", $HostIp, "--bin", (Join-Path $repoRoot $Bin), "--max-size", "$maxOtaBytes")
if ($Flash)        { $pyArgs += "--flash" }
if ($Monitor)      { $pyArgs += "--monitor" }
if ($NoWifiSwitch) { $pyArgs += "--no-wifi-switch" }
if ($Ssid)         { $pyArgs += @("--ssid", $Ssid) }
if ($Pass)         { $pyArgs += @("--password", $Pass) }
if ($Pin)          { $pyArgs += @("--pin", $Pin) }
if ($Port)         { $pyArgs += @("--port", $Port) }

& $pyExe @pyArgs
exit $LASTEXITCODE
