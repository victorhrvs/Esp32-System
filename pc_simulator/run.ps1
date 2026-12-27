param(
    [int]$Zoom = 1,
    [switch]$SmokeTest,
    [switch]$Rebuild,
    [string]$CapturePortrait = "",
    [string]$Bridge = ""
)

$ErrorActionPreference = "Stop"

$simDir = $PSScriptRoot
$buildDir = Join-Path $simDir "build"
$exePath = Join-Path $buildDir "system_pc_sim.exe"

function Add-DirToPath([string]$dir) {
    if ($dir -and (Test-Path $dir) -and ($env:PATH -notlike "*$dir*")) {
        $env:PATH = "$dir;$env:PATH"
    }
}

$machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
$userPath = [Environment]::GetEnvironmentVariable("Path", "User")
$env:PATH = "$userPath;$machinePath;$env:PATH"

if (-not (Get-Command gcc -ErrorAction SilentlyContinue)) {
    $gccExe = Get-ChildItem -Path "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*" -Recurse -Filter gcc.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($gccExe) {
        Add-DirToPath $gccExe.DirectoryName
    }
}

Add-DirToPath "C:\Espressif\tools\cmake\4.0.3\bin"
Add-DirToPath "C:\Espressif\tools\ninja\1.12.1"

if (-not (Get-Command gcc -ErrorAction SilentlyContinue)) {
    throw "gcc nao encontrado no PATH. Instale WinLibs (BrechtSanders.WinLibs.POSIX.UCRT)."
}

if ($Rebuild -or -not (Test-Path (Join-Path $buildDir "build.ninja"))) {
    cmake -S $simDir -B $buildDir -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
    if ($LASTEXITCODE -ne 0) {
        [Console]::Error.WriteLine("Falha na configuracao CMake (exit code $LASTEXITCODE).")
        exit $LASTEXITCODE
    }
}

cmake --build $buildDir
if ($LASTEXITCODE -ne 0) {
    [Console]::Error.WriteLine("Falha no build do simulador (exit code $LASTEXITCODE). Verifique se system_pc_sim.exe nao esta aberto.")
    exit $LASTEXITCODE
}

$argsList = @("--zoom=$Zoom")
if ($SmokeTest) {
    $argsList += "--smoke-test"
}
if ($CapturePortrait -ne "") {
    $argsList += "--capture-portrait=$CapturePortrait"
}
if ($Bridge -ne "") {
    $argsList += "--bridge=$Bridge"
}

& $exePath @argsList
exit $LASTEXITCODE
