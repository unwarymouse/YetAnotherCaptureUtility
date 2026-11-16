# Fetches the third-party shader files of the scaling filters at their pinned commits into third_party\<folder>,
# checks each file's SHA-256 and licence text, and writes third_party\<folder>\NOTE.txt.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set fsr
#
# The fetched files are committed with the program; run this only to add a set or to check one again. A file is
# downloaded under a temporary name and moved into place only when its hash and licence text are as expected;
# otherwise the download is deleted, a file already in place is left untouched, and the script stops with exit
# code 1: the file must not be used, and the owner must be told. Exit code 2: an unknown set. When a later file of a
# set fails, the earlier files of that set are already in place and no NOTE.txt is written.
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
    'nis' = @{
        Folder = 'nvidia-image-scaling'; Repository = 'NVIDIAGameWorks/NVIDIAImageScaling'
        Commit = '35e13ba316c98eeecf16f37eae70ce88019911f6'; Licence = 'MIT'
        Use = 'NIS_Main.hlsl and NIS_Scaler.h are compiled at run time (the scaler, a compute shader) from copies built into yavcu.exe; NIS_Config.h is compiled into yavcu.exe (the constants and the coefficient tables).'
        Files = @(
            @{ Path = 'NIS/NIS_Scaler.h'; Name = 'NIS_Scaler.h'; Sha256 = '2d3bd5b45d6a0c4169fe36dfe349e7ff5a099dff6fb6876f8a3286489f74d3bf'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'NIS/NIS_Config.h'; Name = 'NIS_Config.h'; Sha256 = 'f33c5dd82bb63f3c1cc7cefd86690053de0bd3fe0e730463a5e63e90e7778754'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'NIS/NIS_Main.hlsl'; Name = 'NIS_Main.hlsl'; Sha256 = '46402103801007b402aeeb8481d60b1bda37799bf68b543b32daea65f255f301'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'licence.txt'; Name = 'licence.txt'; Sha256 = '62207f1c0fae72800ea7d28ee108e7dbeb852dde20b00c70fc7b0d235e19e46d'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') }
        )
    }
    'sgsr' = @{
        Folder = 'snapdragon-gsr'; Repository = 'SnapdragonGameStudios/snapdragon-gsr'
        Commit = 'd926f074bcb9d714e179f1ce0fcb9ee2eeb5074e'; Licence = 'BSD 3-clause'
        Use = 'sgsr1_mobile.h is compiled at run time (SGSR 1) from a copy built into yavcu.exe; while it is compiled, its line "#define EdgeSharpness 2.0" is served as "#define EdgeSharpness sgsr_edge_sharpness" so that Sharpness... can set it. The file itself is unchanged.'
        Files = @(
            @{ Path = 'sgsr/v1/include/hlsl/sgsr1_mobile.h'; Name = 'sgsr1_mobile.h'; Sha256 = 'ada85dc193372b520b4c72b766b2eba57797384eda064b935b815655f080aa34'; Markers = @('SPDX-License-Identifier: BSD-3-Clause', 'Qualcomm Innovation Center') },
            @{ Path = 'LICENSE'; Name = 'LICENSE'; Sha256 = 'bc496633d3db8c6ca1362216ec382d361b69c7d5518acd6bbfd91503febfb3ef'; Markers = @('Redistribution and use in source and binary forms', 'Qualcomm Innovation Center') }
        )
    }
    'anime4k' = @{
        Folder = 'anime4k'; Repository = 'bloc97/Anime4K'
        Commit = '7684e9586f8dcc738af08a1cdceb024cc184f426'; Licence = 'MIT'
        Use = 'Anime4K_Upscale_CNN_x2_M.glsl is the original (an mpv user shader), kept for comparison and not built. Anime4K_Upscale_CNN_x2_M.hlsl beside it is the hand port to HLSL that yavcu.exe compiles at run time; every weight and bias in it is copied unchanged, and it keeps the original licence.'
        Files = @(
            @{ Path = 'glsl/Upscale/Anime4K_Upscale_CNN_x2_M.glsl'; Name = 'Anime4K_Upscale_CNN_x2_M.glsl'; Sha256 = '716e02098a68f0d648761f2b96b4dd139e1cb09b174bb369fca3aa34328fff7e'; Markers = @('Permission is hereby granted, free of charge', 'bloc97') },
            @{ Path = 'LICENSE'; Name = 'LICENSE'; Sha256 = '5bad448b737378e3d0c977ad0d0521fa37ad279a7e76ea9a31d9257eeb6953f5'; Markers = @('Permission is hereby granted, free of charge', 'bloc97') }
        )
    }
    'xbr' = @{
        Folder = 'xbr'; Repository = 'libretro/slang-shaders'
        Commit = '259ff81f4b8d63800bdaa752e3f05df3e3df3761'; Licence = 'MIT (the header of the file)'
        Use = 'xbr-lv2-standalone.slang is the original (a libretro shader), kept for comparison and not built. xbr_lv2_2x.hlsl beside it is the hand port to HLSL that yavcu.exe compiles at run time (the parameters at their defaults, drawn at exactly twice the source), and it keeps the original licence. One deliberate difference in the port: the vertex stage of the original multiplies TexCoord by 1.0001 (line 146 of the .slang) and the port leaves that factor out; it scales the position in source texels, so for a source wider than about 2500 pixels it moves the right part of the picture into the next texel (a 3840 wide source is wrong on the odd output columns of its right third), and at exactly twice the source it is not needed.'
        Files = @(
            @{ Path = 'edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang'; Name = 'xbr-lv2-standalone.slang'; Sha256 = '8fd8e802bbd25e73c169cccf343acec79d22cf03fe5febcf3633740dffad2255'; Markers = @('Permission is hereby granted, free of charge', 'Hyllian') }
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
    try {
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $temporary
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $temporary).Hash.ToLower()
        $text = [IO.File]::ReadAllText($temporary)
        $problems = @()
        if ($hash -ne $f.Sha256) { $problems += "its SHA-256 is $hash, expected $($f.Sha256)" }
        foreach ($m in $f.Markers) {
            if (-not $text.Contains($m)) { $problems += "the licence text '$m' is missing" }
        }
        if ($problems.Count) {
            Write-Host "STOP: $($f.Path): $($problems -join '; '). The download was deleted and must not be used; a file already in place was left as it is. Report this to the owner."
            exit 1
        }
        Move-Item -LiteralPath $temporary -Destination $target -Force
    }
    finally {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
    }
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
