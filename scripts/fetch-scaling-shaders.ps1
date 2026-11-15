# Fetches the third-party shader files of the scaling filters at their pinned commits into third_party\<folder>,
# checks each file's SHA-256 and licence text, and writes third_party\<folder>\NOTE.txt.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set fsr
#
# The fetched files are committed with the program; run this only to add a set or to check one again. A file is
# downloaded under a temporary name and moved into place only when its hash and licence text are as expected;
# otherwise the download is deleted, a file already in place is left untouched, and the script stops with exit
# code 1: the file must not be used, and the owner must be told. Exit code 2: an unknown set.
param(
    [Parameter(Mandatory = $true)]
    [string]$Set
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$MitAmd = @('Permission is hereby granted, free of charge', 'Advanced Micro Devices')
$Mit = @('Permission is hereby granted, free of charge')
$Sets = @{
    'fsr' = @{
        Folder = 'fidelityfx-fsr'; Repository = 'GPUOpen-Effects/FidelityFX-FSR'
        Commit = 'a21ffb8f6c13233ba336352bdff293894c706575'; Licence = 'MIT'
        Use = 'ffx_a.h and ffx_fsr1.h are compiled at run time (EASU and RCAS of AMD FSR 1) from copies built into yavcu.exe.'
        Files = @(
            @{ Path = 'ffx-fsr/ffx_a.h'; Name = 'ffx_a.h'; Sha256 = 'f60e2722fcd13989523b9164d776ab382b3692791767f3bf8bb19967f763f3fb'; Markers = $MitAmd },
            @{ Path = 'ffx-fsr/ffx_fsr1.h'; Name = 'ffx_fsr1.h'; Sha256 = '93c3922362ea7fc99cbcc698ca30c98de4f8c246d1fbb0b09e015ddef38ce3a5'; Markers = $MitAmd },
            @{ Path = 'license.txt'; Name = 'license.txt'; Sha256 = 'db089274ce766da70f5b7d791029c3486f9f9e27c8c79c652689603d3192e802'; Markers = $Mit }
        )
    }
    'cas' = @{
        Folder = 'fidelityfx-cas'; Repository = 'GPUOpen-Effects/FidelityFX-CAS'
        Commit = '9fabcc9a2c45f958aff55ddfda337e74ef894b7f'; Licence = 'MIT'
        Use = 'ffx_a.h and ffx_cas.h are compiled at run time (Bilinear + CAS) from copies built into yavcu.exe.'
        Files = @(
            @{ Path = 'ffx-cas/ffx_a.h'; Name = 'ffx_a.h'; Sha256 = 'ab5d9fbcda3399e3793a67e92ccebe510a671e9913a7e3ec74bf00d489162c5f'; Markers = $MitAmd },
            @{ Path = 'ffx-cas/ffx_cas.h'; Name = 'ffx_cas.h'; Sha256 = '3224935584202390ca9bc0149a45973ad2269f4d874abb2ff13625263fc036e0'; Markers = $MitAmd },
            @{ Path = 'LICENSE.txt'; Name = 'LICENSE.txt'; Sha256 = 'e008031a95f6f655def9eaf914118531c9e1055b8ea201eb98b9f95f1af9bec4'; Markers = $Mit }
        )
    }
}
if (-not $Sets.ContainsKey($Set)) {
    Write-Host "Unknown set '$Set'. Known sets: $(($Sets.Keys | Sort-Object) -join ', ')."
    exit 2
}
$s = $Sets[$Set]
$dir = Join-Path $Root (Join-Path 'third_party' $s.Folder)
New-Item -ItemType Directory -Force -Path $dir | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$lines = @()
foreach ($f in $s.Files) {
    $url = "https://raw.githubusercontent.com/$($s.Repository)/$($s.Commit)/$($f.Path)"
    $target = Join-Path $dir $f.Name
    $temporary = "$target.download"
    Write-Host "Fetching $url"
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $temporary
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $temporary).Hash.ToLower()
    $text = [IO.File]::ReadAllText($temporary)
    $problems = @()
    if ($hash -ne $f.Sha256) { $problems += "its SHA-256 is $hash, expected $($f.Sha256)" }
    foreach ($m in $f.Markers) {
        if (-not $text.Contains($m)) { $problems += "the licence text '$m' is missing" }
    }
    if ($problems.Count) {
        Remove-Item -LiteralPath $temporary -Force
        Write-Host "STOP: $($f.Path): $($problems -join '; '). The download was deleted and must not be used; a file already in place was left as it is. Report this to the owner."
        exit 1
    }
    Move-Item -LiteralPath $temporary -Destination $target -Force
    $lines += "  $($f.Path) -> $($f.Name)  sha256 $hash"
}
$note = @(
    "Taken from: https://github.com/$($s.Repository)"
    "Commit: $($s.Commit)"
    "Fetched: $(Get-Date -Format 'yyyy-MM-dd') by scripts\fetch-scaling-shaders.ps1 -Set $Set"
    'Files (path in the repository -> name here, SHA-256 as downloaded):'
) + $lines + @(
    "Licence: $($s.Licence). Each file keeps its own notice. Compatible with YAVCU's GPL-2.0-or-later."
    "Changes: none. $($s.Use)"
)
[IO.File]::WriteAllText((Join-Path $dir 'NOTE.txt'), (($note -join "`n") + "`n"))
Write-Host "Set $Set fetched into $dir."
