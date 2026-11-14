# Dot-source this file:  . "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Generator = 'Visual Studio 18 2026'
$Config = 'RelWithDebInfo'

# One toolchain for every build: the Visual Studio 2026 installation that has the C++ ATL
# component (OBS needs ATL), and the cmake.exe bundled with that installation.
$vsError = 'Visual Studio 2026 with the C++ ATL component (Microsoft.VisualStudio.Component.VC.ATL) is required.'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found. $vsError" }
$CMake = $null
$VsInstance = $null
foreach ($vs in (& $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath)) {
    $candidate = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $candidate) { $CMake = $candidate; $VsInstance = $vs; break }
}
if (-not $CMake) { throw "No suitable Visual Studio installation with its bundled cmake.exe was found. $vsError" }
$CTest = Join-Path (Split-Path $CMake) 'ctest.exe'
