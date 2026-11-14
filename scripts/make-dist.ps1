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

# robocopy never removes what an earlier build left in dist\bin\64bit: obs_smoke.exe (a tool, not
# part of the app) and debug symbols other than those of the app's own programs, which its build
# writes there (yavcu.pdb, yavcu_engine_check.pdb).
$bin = Join-Path $dist 'bin\64bit'
$own = @('yavcu.pdb', 'yavcu_engine_check.pdb')
$leftovers = @(Get-ChildItem -Path $bin -File -Filter 'obs_smoke.exe')
$leftovers += @(Get-ChildItem -Path $bin -File -Filter '*.pdb' | Where-Object { $own -notcontains $_.Name })
foreach ($file in $leftovers) {
    Remove-Item -LiteralPath $file.FullName
    Write-Host "Removed $($file.FullName)"
}
if ($leftovers.Count -eq 0) { Write-Host 'Nothing left by an earlier build was found.' }
Write-Host "dist is up to date: $dist"
