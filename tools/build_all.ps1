param(
    [switch]$S3,
    [switch]$C6,
    [switch]$Unity,
    [switch]$AppOnly,
    [switch]$Reconfigure,
    [switch]$Sequential,
    [int]$Jobs = 6,
    [string]$UnityComponents = ""
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$profilePs1 = "C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1"

if (-not (Test-Path $profilePs1)) {
    throw "Perfil ESP-IDF nao encontrado em: $profilePs1"
}
if ($Jobs -lt 1) {
    throw "-Jobs deve ser >= 1."
}

if (-not $S3 -and -not $C6 -and -not $Unity) {
    $S3 = $true
    $C6 = $true
    $Unity = $true
}

$ninjaTarget = if ($AppOnly) { "app" } else { "all" }
$idfAction = if ($AppOnly) { "app" } else { "build" }

$targets = @()
if ($S3) {
    $bdir = Join-Path $repoRoot "build"
    $useNinja = (-not $Reconfigure) -and (Test-Path (Join-Path $bdir "build.ninja"))
    $targets += [PSCustomObject]@{
        Name      = "ESP32-S3"
        WorkDir   = $repoRoot
        BuildDir  = $bdir
        UseNinja  = $useNinja
        Mode      = if ($useNinja) { "ninja" } else { "idf" }
        IdfArgs   = @($idfAction)
        NinjaArgs = @("-C", $bdir, "-j", "$Jobs", $ninjaTarget)
        RootLock  = (-not $useNinja)
    }
}
if ($C6) {
    $bdir = Join-Path $repoRoot "build_c6"
    $useNinja = (-not $Reconfigure) -and (Test-Path (Join-Path $bdir "build.ninja"))
    $targets += [PSCustomObject]@{
        Name      = "ESP32-C6"
        WorkDir   = $repoRoot
        BuildDir  = $bdir
        UseNinja  = $useNinja
        Mode      = if ($useNinja) { "ninja" } else { "idf" }
        IdfArgs   = @(
            "-B", "build_c6",
            "-D", "IDF_TARGET=esp32c6",
            "-D", "SDKCONFIG=build_c6/sdkconfig",
            "-D", "SDKCONFIG_DEFAULTS=sdkconfig.esp32c6",
            $idfAction
        )
        NinjaArgs = @("-C", $bdir, "-j", "$Jobs", $ninjaTarget)
        RootLock  = (-not $useNinja)
    }
}
if ($Unity) {
    $unityDir = Join-Path $repoRoot "unity-app"
    $bdir = Join-Path $unityDir "build"
    $hasCustomComps = [bool]$UnityComponents.Trim()
    $useNinja = (-not $Reconfigure) -and (-not $hasCustomComps) -and (Test-Path (Join-Path $bdir "build.ninja"))
    $idfArgs = @()
    if ($hasCustomComps) {
        $idfArgs += @("-D", "TEST_COMPONENTS=$UnityComponents")
    }
    $idfArgs += $idfAction
    $targets += [PSCustomObject]@{
        Name      = "Unity"
        WorkDir   = $unityDir
        BuildDir  = $bdir
        UseNinja  = $useNinja
        Mode      = if ($useNinja) { "ninja" } else { "idf" }
        IdfArgs   = $idfArgs
        NinjaArgs = @("-C", $bdir, "-j", "$Jobs", $ninjaTarget)
        RootLock  = $false
    }
}

$workerBlock = {
    param($Target, $ProfilePath, $JobsCount)
    $ErrorActionPreference = "Continue"
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $outputLines = New-Object System.Collections.Generic.List[string]
    $exitCode = 1
    try {
        $null = & $ProfilePath 2>&1
        $env:CMAKE_BUILD_PARALLEL_LEVEL = "$JobsCount"
        Set-Location $Target.WorkDir
        if ($Target.UseNinja) {
            $res = & ninja @($Target.NinjaArgs) 2>&1
        } else {
            $res = & idf.py @($Target.IdfArgs) 2>&1
        }
        $exitCode = $LASTEXITCODE
        foreach ($line in $res) {
            $outputLines.Add([string]$line)
        }
    } catch {
        $outputLines.Add($_.Exception.ToString())
        $exitCode = 1
    }
    $sw.Stop()
    [PSCustomObject]@{
        Name     = $Target.Name
        Mode     = $Target.Mode
        ExitCode = $exitCode
        Seconds  = [Math]::Round($sw.Elapsed.TotalSeconds, 2)
        Output   = ($outputLines -join [Environment]::NewLine)
    }
}

function Invoke-TargetBatch {
    param($Batch, [bool]$RunSequential)
    $results = @()
    if ($Batch.Count -eq 0) {
        return $results
    }
    if ($RunSequential -or $Batch.Count -eq 1) {
        foreach ($t in $Batch) {
            Write-Host ">>> [$($t.Name)] ($($t.Mode) / $ninjaTarget)..." -ForegroundColor Cyan
            $r = & $workerBlock $t $profilePs1 $Jobs
            $results += $r
            if ($r.ExitCode -eq 0) {
                Write-Host "    [$($r.Name)] OK em $($r.Seconds) s" -ForegroundColor Green
            } else {
                Write-Host "    [$($r.Name)] FALHOU (exit $($r.ExitCode)) em $($r.Seconds) s" -ForegroundColor Red
            }
        }
        return $results
    }

    $names = ($Batch | ForEach-Object { "$($_.Name)($($_.Mode))" }) -join ", "
    Write-Host ">>> Paralelo: $names [target=$ninjaTarget, j=$Jobs]..." -ForegroundColor Cyan
    $jobsList = @()
    foreach ($t in $Batch) {
        $jobsList += Start-Job -ScriptBlock $workerBlock -ArgumentList $t, $profilePs1, $Jobs
    }
    $null = Wait-Job -Job $jobsList
    foreach ($j in $jobsList) {
        $r = Receive-Job -Job $j
        Remove-Job -Job $j -Force
        $results += $r
        if ($r.ExitCode -eq 0) {
            Write-Host "    [$($r.Name)] OK em $($r.Seconds) s" -ForegroundColor Green
        } else {
            Write-Host "    [$($r.Name)] FALHOU (exit $($r.ExitCode)) em $($r.Seconds) s" -ForegroundColor Red
        }
    }
    return $results
}

$totalSw = [System.Diagnostics.Stopwatch]::StartNew()
$allResults = @()

# Evita corrida em dependencies.lock quando S3 e C6 precisam reconfigurar via idf.py
$rootLockTargets = @($targets | Where-Object { $_.RootLock })
if ($rootLockTargets.Count -gt 1 -and -not $Sequential) {
    $firstPhase = @($targets | Where-Object { $_.Name -ne "ESP32-C6" })
    $secondPhase = @($targets | Where-Object { $_.Name -eq "ESP32-C6" })
    Write-Host "[INFO] Reconfiguracao detectada: executando S3/Unity em paralelo e C6 na sequencia (evita corrida em dependencies.lock)." -ForegroundColor Yellow
    $allResults += Invoke-TargetBatch -Batch $firstPhase -RunSequential $false
    $allResults += Invoke-TargetBatch -Batch $secondPhase -RunSequential $true
} else {
    $allResults += Invoke-TargetBatch -Batch $targets -RunSequential ([bool]$Sequential)
}

$totalSw.Stop()
$totalSec = [Math]::Round($totalSw.Elapsed.TotalSeconds, 2)

Write-Host ""
Write-Host "=== Resumo (total wall-clock: $totalSec s) ===" -ForegroundColor Cyan
$failed = @()
foreach ($r in $allResults) {
    $status = if ($r.ExitCode -eq 0) { "OK" } else { "FALHA($($r.ExitCode))" }
    Write-Host ("  {0,-10} {1,-6} {2,7} s  ({3})" -f $r.Name, $r.Mode, $r.Seconds, $status)
    if ($r.ExitCode -ne 0) {
        $failed += $r
    }
}

foreach ($f in $failed) {
    Write-Host ""
    Write-Host "=== Saida de erro: $($f.Name) ===" -ForegroundColor Red
    Write-Host $f.Output
}

# Exibe avisos de compilacao do projeto se houver
foreach ($r in $allResults) {
    $projWarns = ($r.Output -split "`r?`n") | Where-Object {
        ($_ -match 'warning:') -and ($_ -notmatch 'esp-idf|managed_components|Kconfig|Deprecation')
    }
    if ($projWarns) {
        Write-Host ""
        Write-Host "=== Warnings em $($r.Name) ===" -ForegroundColor Yellow
        $projWarns | Select-Object -First 20 | ForEach-Object { Write-Host $_ }
    }
}

if ($failed.Count -gt 0) {
    exit 1
}
exit 0
