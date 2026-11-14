# Configures, builds and dev-installs OBS from the owner's clone. Takes 10 to 30 minutes
# the first time and downloads about 1 GB of dependency packs into obs-studio\.deps.
param([string[]]$ExtraOptions = @())
. "$PSScriptRoot\env.ps1"
$obs = Join-Path $Root 'obs-studio'

# OBS needs the C++ ATL headers (win-dshow's virtual camera, obs-qsv11, frontend-tools).
# Build with the Visual Studio instance that has the ATL component, using that instance's
# own cmake.exe, so the Win32 helper tree in build_x86 (configured by OBS itself) uses it too.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsAtl = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath | Select-Object -First 1
if (-not $vsAtl) { throw 'No Visual Studio 2026 instance has the C++ ATL component (Microsoft.VisualStudio.Component.VC.ATL). OBS needs it.' }
$obsCMake = Join-Path $vsAtl 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $obsCMake)) { throw "cmake.exe was not found in $vsAtl." }

$options = @('-DENABLE_BROWSER=OFF', '-DENABLE_WEBSOCKET=OFF', '-DENABLE_SCRIPTING=OFF',
    "-DCMAKE_GENERATOR_INSTANCE=$($vsAtl -replace '\\', '/')") + $ExtraOptions

Push-Location $obs
try {
    & $obsCMake --preset windows-x64 @options
    if ($LASTEXITCODE) { throw "OBS configure failed (exit code $LASTEXITCODE)." }
    & $obsCMake --build --preset windows-x64 --parallel
    if ($LASTEXITCODE) { throw "OBS build failed (exit code $LASTEXITCODE)." }
    & $obsCMake --install build_x64 --config $Config --component Development --prefix (Join-Path $obs 'build_x64\install-dev')
    if ($LASTEXITCODE) { throw "OBS development install failed (exit code $LASTEXITCODE)." }
}
finally { Pop-Location }
Write-Host 'OBS build complete.'
