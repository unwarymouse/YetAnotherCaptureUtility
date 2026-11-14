# Dot-source this file:  . "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Generator = 'Visual Studio 18 2026'
$Config = 'RelWithDebInfo'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found. Visual Studio 2026 is required.' }
$CMake = $null
foreach ($vs in (& $vswhere -all -products * -property installationPath)) {
    $candidate = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $candidate) { $CMake = $candidate; break }
}
if (-not $CMake) { throw 'cmake.exe was not found in any Visual Studio installation.' }
$CTest = Join-Path (Split-Path $CMake) 'ctest.exe'
