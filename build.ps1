# Baut Show Me. Voraussetzung: Visual Studio 2022 (C++-Workload) mit Windows SDK 10.0.26100.
#   ./build.ps1            Release bauen und Tests ausführen
#   ./build.ps1 -Config Debug
param([ValidateSet('Release', 'Debug')][string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio 2022 wurde nicht gefunden.' }
$vs = & $vswhere -latest -version '[17.0,18.0)' -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Die C++-Werkzeuge von Visual Studio 2022 fehlen.' }
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) { $cmake = (Get-Command cmake).Source }
$out = Join-Path $root 'build'
& $cmake -S $root -B $out -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_GENERATOR_INSTANCE=$vs" '-DCMAKE_SYSTEM_VERSION=10.0.26100.0' | Out-Null
if ($LASTEXITCODE) { throw 'CMake-Konfiguration fehlgeschlagen.' }
& $cmake --build $out --config $Config --parallel 4 -- /nologo /v:minimal
if ($LASTEXITCODE) { throw 'Build fehlgeschlagen.' }
& (Join-Path $out "$Config\showme_tests.exe")
if ($LASTEXITCODE) { throw 'Tests fehlgeschlagen.' }
