<#
.SYNOPSIS
    Gauderio UI Kit — Build, Test & Showcase Helper (Windows)
.EXAMPLE
    .\scripts\build.ps1
    .\scripts\build.ps1 -RunTests -RunShowcase
#>
param(
    [string]$Preset = "windows-clang-release",
    [switch]$RunTests,
    [switch]$RunSpikes,
    [switch]$RunShowcase,
    [switch]$RenderPreviews
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

# Automatically prepend portable toolchain if cmake/clang++ aren't on system PATH
$tc = Join-Path $env:USERPROFILE '.local\guik-toolchain'
if (Test-Path $tc) {
    $llvmBin  = Get-ChildItem (Join-Path $tc 'llvm-mingw') -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
    $cmakeBin = Get-ChildItem (Join-Path $tc 'cmake') -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
    $extra = @()
    if ($llvmBin)  { $extra += (Join-Path $llvmBin.FullName 'bin') }
    if ($cmakeBin) { $extra += (Join-Path $cmakeBin.FullName 'bin') }
    $extra += (Join-Path $tc 'ninja')
    $extra += (Join-Path $tc 'git\cmd')
    $env:PATH = (($extra | Where-Object { Test-Path $_ }) -join ';') + ';' + $env:PATH
}

$depsDir = (Join-Path $env:USERPROFILE '.local\guik-deps') -replace '\\','/'
Write-Host "[guik] Configuring preset: $Preset" -ForegroundColor Cyan
cmake --preset $Preset "-DFETCHCONTENT_BASE_DIR=$depsDir"

Write-Host "[guik] Building preset: $Preset" -ForegroundColor Cyan
cmake --build --preset $Preset

$binDir = Join-Path $repoRoot "build\$Preset"

if ($RunTests) {
    Write-Host "[guik] Running Catch2 + WCAG 2.1 AA+/AAA + Golden Image tests..." -ForegroundColor Green
    & (Join-Path $binDir 'guik_tests.exe')
}

if ($RunSpikes) {
    Write-Host "[guik] Running Phase 0 Risk Spikes & Benchmarks..." -ForegroundColor Yellow
    foreach ($s in @('spike_01_multiwindow_rhi','spike_02_win32_chrome','spike_03_text_shaping_bidi','spike_04_realtime_sync_wakeup','spike_05_gpu_benchmarks')) {
        & (Join-Path $binDir "$s.exe")
    }
}

if ($RenderPreviews) {
    $prevDir = Join-Path $binDir 'previews'
    Start-Process -FilePath (Join-Path $binDir 'guik_showcase.exe') -ArgumentList "--render-preview `"$prevDir`"" -Wait
}

if ($RunShowcase) {
    & (Join-Path $binDir 'guik_showcase.exe')
}
