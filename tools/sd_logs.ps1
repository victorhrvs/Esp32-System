param(
    [switch]$All,
    [switch]$Clear,
    [switch]$StopSession,
    [switch]$NoWifiSwitch,
    [switch]$ResetWifi,
    [string]$Analyze = "",
    [string]$OutDir = "sd_logs_downloads",
    [string]$HostIp = "192.168.4.1",
    [string]$Ssid = "",
    [string]$Pass = "",
    [string]$Pin = ""
)

$ErrorActionPreference = "Stop"

$pyExe = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
$toolPy = Join-Path $PSScriptRoot "sd_logs.py"

if (-not (Test-Path $pyExe)) {
    throw "Python do ambiente ESP-IDF nao encontrado em: $pyExe"
}

$pyArgs = @($toolPy, "--host", $HostIp, "--out-dir", $OutDir)
if ($All)          { $pyArgs += "--all" }
if ($Clear)        { $pyArgs += "--clear" }
if ($StopSession)  { $pyArgs += "--stop-session" }
if ($NoWifiSwitch) { $pyArgs += "--no-wifi-switch" }
if ($ResetWifi)    { $pyArgs += "--reset-wifi" }
if ($Analyze)      { $pyArgs += @("--analyze", $Analyze) }
if ($Ssid)         { $pyArgs += @("--ssid", $Ssid) }
if ($Pass)         { $pyArgs += @("--password", $Pass) }
if ($Pin)          { $pyArgs += @("--pin", $Pin) }

& $pyExe @pyArgs
exit $LASTEXITCODE
