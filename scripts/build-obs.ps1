# Configures, builds and dev-installs OBS from the owner's clone. Measured on this machine:
# about 2 minutes once the dependency packs are present; the first run takes longer because it
# downloads about 1 GB of dependency packs into obs-studio\.deps.
param([string[]]$ExtraOptions = @())
. "$PSScriptRoot\env.ps1"
$obs = Join-Path $Root 'obs-studio'

# env.ps1 picks the Visual Studio instance with the C++ ATL component (OBS needs it for
# win-dshow's virtual camera, obs-qsv11 and frontend-tools) and that instance's own cmake.exe,
# so the Win32 helper tree in build_x86 (configured by OBS itself) uses it too.
$options = @('-DENABLE_BROWSER=OFF', '-DENABLE_WEBSOCKET=OFF', '-DENABLE_SCRIPTING=OFF',
    "-DCMAKE_GENERATOR_INSTANCE=$($VsInstance -replace '\\', '/')") + $ExtraOptions

# YAVCU's patches to OBS (patches\obs-studio\*.patch), applied once: a patch that is already in the tree is left as it is.
foreach ($patch in Get-ChildItem (Join-Path $Root 'patches\obs-studio') -Filter *.patch | Sort-Object Name) {
    # git writes its refusal to stderr, which -ErrorAction Stop would turn into an error: only the exit code is wanted.
    $applied = & { $ErrorActionPreference = 'Continue'; git -C $obs apply --reverse --check $patch.FullName 2>&1 | Out-Null; -not $LASTEXITCODE }
    if ($applied) { Write-Host "OBS patch already applied: $($patch.Name)"; continue }
    git -C $obs apply $patch.FullName
    if ($LASTEXITCODE) { throw "OBS patch $($patch.Name) does not apply. Is obs-studio at the commit the README names?" }
    Write-Host "OBS patch applied: $($patch.Name)"
}
$global:LASTEXITCODE = 0

Push-Location $obs
try {
    & $CMake --preset windows-x64 @options
    if ($LASTEXITCODE) { throw "OBS configure failed (exit code $LASTEXITCODE)." }
    & $CMake --build --preset windows-x64 --parallel
    if ($LASTEXITCODE) { throw "OBS build failed (exit code $LASTEXITCODE)." }
    & $CMake --install build_x64 --config $Config --component Development --prefix (Join-Path $obs 'build_x64\install-dev')
    if ($LASTEXITCODE) { throw "OBS development install failed (exit code $LASTEXITCODE)." }
}
finally { Pop-Location }
Write-Host 'OBS build complete.'
