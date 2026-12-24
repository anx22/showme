# Baut Show Me. Voraussetzung: Visual Studio 2022 (C++-Workload) mit Windows SDK 10.0.26100.
#   ./build.ps1            Release bauen und Tests ausführen
#   ./build.ps1 -Config Debug
#   ./build.ps1 -Package   zusätzlich dist/ShowMe-<Version>-win-x64.zip mit Prüfsumme erzeugen
param([ValidateSet('Release', 'Debug')][string]$Config = 'Release', [switch]$Package)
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
if ($Package) {
    if ($Config -ne 'Release') { throw 'Ein Paket entsteht nur aus dem Release-Build.' }
    $exe = Join-Path $out 'Release\ShowMe.exe'
    $name = "ShowMe-$((Get-Item $exe).VersionInfo.ProductVersion)-win-x64"
    $dist = Join-Path $root 'dist'
    $folder = Join-Path $dist $name
    if (Test-Path $folder) { Remove-Item $folder -Recurse -Force }
    New-Item -ItemType Directory -Force $folder | Out-Null
    Copy-Item $exe $folder
    Copy-Item (Join-Path $root 'LICENSE') (Join-Path $folder 'LICENSE.txt')
    Copy-Item (Join-Path $root 'assets\Archivo-OFL.txt') $folder
    Copy-Item (Join-Path $root 'assets\pawnio\COPYING') (Join-Path $folder 'PawnIO-Modul-LGPL.txt')
    Compress-Archive -Path $folder -DestinationPath "$folder.zip" -Force
    $hash = { param($file) "$((Get-FileHash $file -Algorithm SHA256).Hash.ToLower())  $(Split-Path $file -Leaf)" }
    & $hash "$folder.zip"; & $hash $exe
    Set-Content (Join-Path $dist 'SHA256SUMS.txt') @((& $hash "$folder.zip"), (& $hash $exe))
}
