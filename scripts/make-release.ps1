# Makes the two release zips in release\:
#   YAVCU-<version>-win64.zip   the program: a clean copy of dist\ without this PC's settings, caches, shaders, screenshots,
#                               profiles, the test programs and debug symbols
#   YAVCU-<version>-source.zip  the source: every file git tracks at HEAD (git archive), so nothing ignored or uncommitted
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-release.ps1 [-Version 0.1.0] [-KeepSymbols]
#
# Build first (build.bat); this script packages what is in dist\ and does not build. Without -Version the name is
# git describe's (a tag, or the short commit). It stops when the working tree has uncommitted changes, so the program zip
# and the source zip come from the same commit; -AllowDirty skips that check.
param(
    [string]$Version = '',
    [switch]$KeepSymbols,
    [switch]$AllowDirty
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $Root 'dist'
$bin = Join-Path $dist 'bin\64bit'
$out = Join-Path $Root 'release'

if (-not (Test-Path (Join-Path $bin 'yavcu.exe'))) { throw 'dist\bin\64bit\yavcu.exe not found. Run build.bat first.' }
foreach ($required in 'LICENSE.txt', 'THIRD_PARTY_NOTICES.txt', 'third-party-licences\obs-deps') {
    if (-not (Test-Path (Join-Path $bin $required))) { throw "dist\bin\64bit\$required not found. Run build.bat first." }
}
$dirty = git -C $Root status --porcelain --untracked-files=no
if ($LASTEXITCODE) { throw 'git status failed.' }
if ($dirty -and -not $AllowDirty) { throw "The working tree has uncommitted changes:`n$($dirty -join "`n")`nCommit them, or pass -AllowDirty." }
if (-not $Version) {
    $Version = (git -C $Root describe --tags --always --dirty).Trim()
    if ($LASTEXITCODE) { throw 'git describe failed.' }
}
$Version = $Version.TrimStart('v')
$name = "YAVCU-$Version"
New-Item -ItemType Directory -Force $out | Out-Null

# --- Program zip --------------------------------------------------------------------------------------------------------
# Left out, relative to dist\bin\64bit: what a run of the program or of a check writes beside yavcu.exe, the checks'
# programs, and debug symbols.
$excludeFiles = @('yavcu.ini', 'filters.json', 'plugin_loading.txt', '*.log', 'yavcu_*check*.exe', 'yavcu_game_target*.exe')
if (-not $KeepSymbols) { $excludeFiles += '*.pdb' }
$excludeDirs = @('shader-cache', 'shader-cache-checks', 'shaders', 'screenshots', 'profiles', 'recordings')

$stage = Join-Path $out "stage\$name"
if (Test-Path (Join-Path $out 'stage')) { Remove-Item -Recurse -Force (Join-Path $out 'stage') }
New-Item -ItemType Directory -Force $stage | Out-Null
# Everything but bin\64bit as it is, then bin\64bit with the exclusions (robocopy's /XF and /XD apply at every depth, so
# bin\64bit is copied on its own and only its own top-level folders are left out).
robocopy $dist $stage /E /XD $bin /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy of dist failed (exit code $LASTEXITCODE)." }
$stageBin = Join-Path $stage 'bin\64bit'
$xd = $excludeDirs | ForEach-Object { Join-Path $bin $_ }
robocopy $bin $stageBin /E /XF @excludeFiles /XD @xd /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy of bin\64bit failed (exit code $LASTEXITCODE)." }
$global:LASTEXITCODE = 0
Copy-Item (Join-Path $Root 'README.md') (Join-Path $stage 'README.md')

# Nothing of this PC may be left: no settings, logs or user folders anywhere in the copy.
$leaks = @(Get-ChildItem -Recurse -File $stage | Where-Object {
        $_.Name -in @('yavcu.ini', 'filters.json', 'plugin_loading.txt') -or $_.Extension -eq '.log'
    })
$leaks += @(Get-ChildItem -Recurse -Directory $stageBin -Depth 0 | Where-Object { $_.Name -in $excludeDirs })
if ($leaks.Count) { throw "Left in the program zip:`n$(($leaks | ForEach-Object FullName) -join "`n")" }

$programZip = Join-Path $out "$name-win64.zip"
if (Test-Path $programZip) { Remove-Item -Force $programZip }
# Not Compress-Archive or ZipFile.CreateFromDirectory: under Windows PowerShell 5 both write '\' into the entry names,
# which other unzip tools do not read as folders. Each entry is named here, with '/'.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$base = Split-Path -Parent $stage
$archive = [IO.Compression.ZipFile]::Open($programZip, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in Get-ChildItem -Recurse -File $stage) {
        $entry = $file.FullName.Substring($base.Length + 1).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry,
            [IO.Compression.CompressionLevel]::Optimal)
    }
}
finally { $archive.Dispose() }
Remove-Item -Recurse -Force (Join-Path $out 'stage')

# --- Source zip ---------------------------------------------------------------------------------------------------------
$sourceZip = Join-Path $out "$name-source.zip"
if (Test-Path $sourceZip) { Remove-Item -Force $sourceZip }
git -C $Root archive --format=zip --prefix="$name-source/" -o $sourceZip HEAD
if ($LASTEXITCODE) { throw 'git archive failed.' }

foreach ($zip in $programZip, $sourceZip) {
    Write-Host ('{0}  {1:N1} MB' -f $zip, ((Get-Item $zip).Length / 1MB))
}
Write-Host "Release zips for $Version are in $out"
