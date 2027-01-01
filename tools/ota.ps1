param(
    [switch]$Build,
    [switch]$Flash,
    [switch]$Monitor,
    [switch]$SuperMini,
    [switch]$C6,
    [switch]$NoWifiSwitch,
    [switch]$ResetWifi,
    [string]$Bin = "",
    [string]$HostIp = "192.168.4.1",
    [string]$Ssid = "",
    [string]$Pass = "",
    [string]$Pin = "",
    [string]$Port = ""
)

$ErrorActionPreference = "Stop"

if ($SuperMini -and $C6) {
    throw "Use apenas um perfil por vez: -SuperMini ou -C6."
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$pyExe = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
$toolPy = Join-Path $PSScriptRoot "ota_tool.py"

if (-not (Test-Path $pyExe)) {
    throw "Python do ambiente ESP-IDF nao encontrado em: $pyExe"
}

if (-not $Bin) {
    if ($SuperMini) {
        $Bin = "build_supermini\esp32s3_system.bin"
    } elseif ($C6) {
        $Bin = "build_c6\esp32s3_system.bin"
    } else {
        $Bin = "build\esp32s3_system.bin"
    }
}

$chipName = if ($C6) { "esp32c6" } else { "esp32s3" }
$maxOtaBytes = if ($SuperMini) { 2031616 } elseif ($C6) { 3670016 } else { 4194304 }

if (-not $Build -and -not $Flash -and -not $Monitor) {
    $Build = $true
    $Flash = $true
    $Monitor = $true
}

if ($Build) {
    if ($SuperMini) {
        Write-Host "=== [1/3] Build do perfil SuperMini OTA (4 MB, headless bench) ===" -ForegroundColor Cyan
    } elseif ($C6) {
        Write-Host "=== [1/3] Build do perfil Waveshare ESP32-C6-Touch-LCD-1.47 (8 MB, OTA) ===" -ForegroundColor Cyan
    } else {
        Write-Host "=== [1/3] Build do firmware principal (esp32s3_system) ===" -ForegroundColor Cyan
    }
    Push-Location $repoRoot
    try {
        . C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
        if ($SuperMini) {
            idf.py -B build_supermini -D SDKCONFIG=build_supermini/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.supermini build
        } elseif ($C6) {
            idf.py -B build_c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build_c6/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.esp32c6 build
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

$pyArgs = @($toolPy, "--host", $HostIp, "--bin", (Join-Path $repoRoot $Bin), "--max-size", "$maxOtaBytes", "--chip", $chipName)
if ($Flash)        { $pyArgs += "--flash" }
if ($Monitor)      { $pyArgs += "--monitor" }
if ($NoWifiSwitch) { $pyArgs += "--no-wifi-switch" }
if ($ResetWifi)    { $pyArgs += "--reset-wifi" }
if ($Ssid)         { $pyArgs += @("--ssid", $Ssid) }
if ($Pass)         { $pyArgs += @("--password", $Pass) }
if ($Pin)          { $pyArgs += @("--pin", $Pin) }
if ($Port)         { $pyArgs += @("--port", $Port) }

& $pyExe @pyArgs
exit $LASTEXITCODE
