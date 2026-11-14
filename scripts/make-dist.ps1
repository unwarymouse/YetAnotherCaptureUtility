# Copies the OBS runtime tree into dist\ (without OBS's own program and without debug symbols).
. "$PSScriptRoot\env.ps1"
$run = Join-Path $Root "obs-studio\build_x64\rundir\$Config"
$dist = Join-Path $Root 'dist'
if (-not (Test-Path (Join-Path $run 'bin\64bit\obs.dll'))) {
    throw "OBS build output not found at $run. Run scripts\build-obs.ps1 first."
}
robocopy $run $dist /E /NFL /NDL /NJH /NJS /NP /XF obs64.exe *.pdb | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed (exit code $LASTEXITCODE)." }
$global:LASTEXITCODE = 0
Write-Host "dist is up to date: $dist"
