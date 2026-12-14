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

$WorkspaceDeps = Join-Path (Split-Path -Parent $repoRoot) '.guik-deps'
$UserDeps = Join-Path $env:USERPROFILE '.local\guik-deps'
$ConfigArgs = @('--preset', $Preset)
if (Test-Path (Join-Path $WorkspaceDeps 'sdl3-src')) {
    $ConfigArgs += "-DGUIK_DEPS_DIR=$($WorkspaceDeps -replace '\\','/')"
} elseif (Test-Path (Join-Path $UserDeps 'sdl3-src')) {
    $ConfigArgs += "-DGUIK_DEPS_DIR=$($UserDeps -replace '\\','/')"
}

Write-Host "[guik] Configuring preset: $Preset" -ForegroundColor Cyan
& cmake @ConfigArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$LocalDepsDir = Join-Path $repoRoot "build\$Preset\_deps"
if (Test-Path $LocalDepsDir) {
    foreach ($srcDir in (Get-ChildItem $LocalDepsDir -Directory -Filter '*-src' -ErrorAction SilentlyContinue)) {
        $target = Join-Path $WorkspaceDeps $srcDir.Name
        if (-not (Test-Path $target)) {
            New-Item -ItemType Directory -Force -Path $WorkspaceDeps | Out-Null
            Copy-Item -Path $srcDir.FullName -Destination $target -Recurse
        }
    }
}

Write-Host "[guik] Building preset: $Preset" -ForegroundColor Cyan
cmake --build --preset $Preset
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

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
