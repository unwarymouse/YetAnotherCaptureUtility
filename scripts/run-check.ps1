# Runs one check of yavcu.exe, waits for it, prints its report and returns its exit code.
#
#   scripts\run-check.ps1 -Mode selftest  [-Report path]
#   scripts\run-check.ps1 -Mode ui        [-Report path]
#   scripts\run-check.ps1 -Mode live      [-Seconds n] [-Device text] [-Fps n] [-Report path]
#   ... -Mode live [-Seconds n] [-Device text] [-Fps n [-FrameGen off|auto|always|adaptive|x3|x4|driver [-Display 0|1|2]]] [-Report path]
#       -Display: the screen of the check's window: 0 Windows chooses (it differs from run to run),
#       1 the primary, 2 the next one. Timing figures depend on the screen's refresh rate.
#   ... -Mode live ... -FrameGen off|auto|always|adaptive|x3|x4|driver -Display 0|1|2 [-Filter <filter>] [-Target <fps>]
#       -Filter: the window's scaling filter by its yavcu.ini value (bilinear, nearest, integer, sharp_bilinear,
#       lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k, xbr); needs -Display (the program takes them in order).
#       -Target: Adaptive's target frame rate, 0 (the monitor's refresh rate) or 30 to 240; needs -FrameGen adaptive and
#       -Display; without -Filter, bilinear is passed in its place (the program takes the arguments in order).
#   ... -Mode live ... -Display 0|1|2 [-Filter <filter>] [-Target <fps>] [-SyncTest]
#       -SyncTest: five sync tests after the measuring period: the PC beeps five times at half volume; printed, not judged.
#   ... -Mode live ... [-Limit <fps>]: the window's frame rate limit, 1 to 240; frame generation off.
#   ... -Mode selftest|live ... [-Renderer d3d10|d3d11|d3d12]: the output's renderer (plan 16); the self-test on Direct3D 12 and on Direct3D 10 are also the
#       ctest entries selftest-d3d12 and selftest-d3d10. On the program's command line it comes after the positional arguments, before --limit.
#   ... -Mode live ... [-Preview]: the preview window is open during the measuring period; its figures are printed and judged
#       beside the main window's (plan 13). The order on the program's command line: --gpu, --renderer, --fullscreen, --flow-scale,
#       --performance, --limit, --preview, --sync-test, --record.
#   ... -Mode live ... [-Gpu <number|name>]: the GPU the whole program uses (plan 23), as Video > Preferred GPU's number (0 is
#       Automatic, 1 and up the menu's entries) or a GPU's written name (a name with spaces is passed as -Window's text is); an
#       unknown one ends the program (exit code 2) before anything starts. The report prints "gpu: ..." and checks that the engine
#       runs on it. On the program's command line it comes after the positional arguments, before --renderer.
#   ... -Mode live ... [-FlowScale 100|50|25] [-Performance]: the window's Flow Scale and Performance Mode (plan 20), the program's own
#       frame generator's quality settings (Adaptive, x3, x4); the default is 100 % and Performance Mode off. The report prints
#       "generator quality: ..." and the adaptive line carries both. The order on the program's command line: --gpu, --renderer,
#       --fullscreen, --flow-scale, --performance, --limit, --preview, --sync-test, --record.
#   ... -Mode live ... [-Fullscreen]: the window is fullscreen (View > Fullscreen) during the warm-up and the measuring period and
#       leaves it before the checks that read the status bar; the report prints "fullscreen: yes" (plan 18). For -FrameGen driver.
#       With -Fullscreen the sync tests (-SyncTest) and the saved picture are taken after leaving fullscreen, in the window.
#       -Fullscreen -Preview puts the fullscreen main window over the preview window.
#   ... -Mode live -Window <text> [-Seconds n] [other live options] [-Report path]: captures the window whose title contains the text
#       (case-insensitive; the first one, topmost first) with its program's sound, in place of a capture card (plan 21). It takes
#       the place of -Device and cannot be given with it. -Fps is not used by a window (it has no chosen rate) but is still needed
#       with -FrameGen, which the program reads after it. The report prints "window: <row text>".
#   ... -Mode live -Game <text> [-Seconds n] [other live options] [-Report path]: captures a game with game capture (plan 22), with
#       the game's sound, in place of a capture card; it takes the place of -Device and cannot be given with it or with -Window.
#       With text the first window whose title contains it (case-insensitive; console windows skipped); with an empty text
#       (-Game '') any fullscreen game. The game must be running (hooking takes about 2 s for a window that already exists; a
#       game started after the check takes about 8 s, and at most 30 s are waited). The report prints "game: any fullscreen" or
#       "game: <row text>" and, at the end, whether a game was hooked and its title. Like -Window it needs -Fps with -FrameGen.
#   ... -Mode live ... [-Record <encoder>]: the measuring period is recorded (plan 27) with OBS's encoder, High quality, MKV, into
#       %TEMP%\yavcu-live-record, and the file is read with ffprobe (from the OBS dependency pack), judged for its frame count (the
#       capture's rate times the seconds, within 5 %) and deleted. The encoder is a Recording Settings value: x264, x264_lowcpu, amd,
#       amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv or qsv_av1; an unknown one ends the program (exit code 2). With
#       -SyncTest the sync tests run during the recording (the owner compares the file's flash and beep). It is the last flag on the
#       program's command line, after --sync-test.
#   scripts\run-check.ps1 -Mode first-run [-Device text] [-Report path]
#
# yavcu.exe is a GUI program: started from a console it returns at once and prints nothing, so this
# script starts it and waits. The live and first-run checks open the capture card; they are refused
# while OBS Studio (obs64) is running, which would hold the card. A live check of a window (-Window) or a game (-Game)
# opens no card, so it is not refused. This script never starts or stops OBS Studio.
#
# The report path is made a full path here (relative to the current PowerShell location) and its
# folder is created when missing. The report and the files a check keeps beside it are deleted
# before the check starts, so an older report cannot be printed as this run's.
#
# Exit code: the check's own (0 passed, 1 failed, 2 wrong arguments, 3 a stop() watchdog fired),
# 4 when the script refused to start the check (including a -Window or -Game outside the live mode, or -Window, -Game and -Device together, a wrong -Fps, -FrameGen, -Display, -Filter, -Target, -Limit or -Renderer, or -Preview, -Fullscreen or -SyncTest outside the live mode, or -Sound outside the selftest and ui modes, or -FlowScale outside the live mode or with a value other than 100, 50 or 25, or -Performance outside the live mode, or -Gpu outside the live mode or empty, or -Record outside the live mode or with a value that is not an encoder), or 5 when the check did not end within its time
# limit (the mode's own duration plus 120 seconds) and the script ended it.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('selftest', 'ui', 'live', 'first-run')]
    [string]$Mode,
    [int]$Seconds = 60,
    [string]$Device = '',
    [string]$Window = '',
    [string]$Game = '',
    [int]$Fps = 0,
    [string]$FrameGen = '',
    [int]$Display = 0,
    [string]$Filter = '',
    [int]$Target = 0,
    [int]$Limit = 0,
    [string]$Renderer = '',
    [string]$Gpu = '',
    [switch]$Preview,
    [switch]$Fullscreen,
    [int]$FlowScale = 100,
    [switch]$Performance,
    [switch]$SyncTest,
    [string]$Record = '',
    [switch]$Sound,
    [string]$Report = ''
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $Root 'dist\bin\64bit'
$exe = Join-Path $bin 'yavcu.exe'
if (-not (Test-Path $exe)) {
    Write-Host "yavcu.exe was not found at $exe. Run build.bat first."
    exit 4
}
$windowGiven = $PSBoundParameters.ContainsKey('Window')
if ($windowGiven -and ($Mode -ne 'live' -or $PSBoundParameters.ContainsKey('Device'))) {
    Write-Host "-Window applies to the live mode only and cannot be used with -Device. The check was not started."
    exit 4
}
if ($windowGiven -and -not $Window) {
    Write-Host "-Window needs part of a window's title. The check was not started."
    exit 4
}
$gameGiven = $PSBoundParameters.ContainsKey('Game')
if ($gameGiven -and ($Mode -ne 'live' -or $PSBoundParameters.ContainsKey('Device') -or $windowGiven)) {
    Write-Host "-Game applies to the live mode only and cannot be used with -Device or -Window. The check was not started."
    exit 4
}
$fpsGiven = $PSBoundParameters.ContainsKey('Fps')
if ($fpsGiven -and $Mode -ne 'live') {
    Write-Host "-Fps applies to the live mode only. The check was not started."
    exit 4
}
$frameGenGiven = $PSBoundParameters.ContainsKey('FrameGen')
if ($frameGenGiven -and $Mode -ne 'live') {
    Write-Host "-FrameGen applies to the live mode only. The check was not started."
    exit 4
}
if ($frameGenGiven -and (@('off', 'auto', 'always', 'adaptive', 'x3', 'x4', 'driver') -notcontains $FrameGen.ToLower())) {
    Write-Host "-FrameGen must be off, auto, always, adaptive, x3, x4 or driver. The check was not started."
    exit 4
}
$displayGiven = $PSBoundParameters.ContainsKey('Display')
if ($displayGiven -and ($Mode -ne 'live' -or -not $frameGenGiven)) {
    Write-Host "-Display applies to the live mode only and needs -Fps and -FrameGen as well (the program takes them in that order). The check was not started."
    exit 4
}
if ($displayGiven -and (@(0, 1, 2) -notcontains $Display)) {
    Write-Host "-Display must be 0, 1 or 2. The check was not started."
    exit 4
}
if ($frameGenGiven -and -not $fpsGiven) {
    Write-Host "-FrameGen needs -Fps as well (the program takes them in that order). The check was not started."
    exit 4
}
$filterGiven = $PSBoundParameters.ContainsKey('Filter')
$filters = @('bilinear', 'nearest', 'integer', 'sharp_bilinear', 'lanczos', 'bilinear_cas', 'fsr1', 'nis', 'sgsr', 'anime4k', 'xbr')
if ($filterGiven -and ($Mode -ne 'live' -or -not $displayGiven)) {
    Write-Host "-Filter applies to the live mode only and needs -Fps, -FrameGen and -Display as well (the program takes them in that order). The check was not started."
    exit 4
}
if ($filterGiven -and ($filters -notcontains $Filter.ToLower())) {
    Write-Host "-Filter must be one of $($filters -join ', '). The check was not started."
    exit 4
}
$targetGiven = $PSBoundParameters.ContainsKey('Target')
if ($targetGiven -and ($Mode -ne 'live' -or -not $displayGiven -or $FrameGen.ToLower() -ne 'adaptive')) {
    Write-Host "-Target applies to the live mode with -FrameGen adaptive only and needs -Fps and -Display as well (the program takes them in that order). The check was not started."
    exit 4
}
if ($targetGiven -and $Target -ne 0 -and ($Target -lt 30 -or $Target -gt 240)) {
    Write-Host "-Target must be 0 (the monitor's refresh rate) or a whole number from 30 to 240. The check was not started."
    exit 4
}

$limitGiven = $PSBoundParameters.ContainsKey('Limit')
if ($limitGiven -and ($Mode -ne 'live' -or $Limit -lt 1 -or $Limit -gt 240 -or ($frameGenGiven -and $FrameGen.ToLower() -ne 'off'))) {
    Write-Host "-Limit applies to the live mode only, takes 1 to 240, and needs frame generation off (no -FrameGen, or -FrameGen off). The check was not started."
    exit 4
}

$rendererGiven = $PSBoundParameters.ContainsKey('Renderer')
if ($rendererGiven -and (($Mode -ne 'live' -and $Mode -ne 'selftest') -or @('d3d10', 'd3d11', 'd3d12') -notcontains $Renderer.ToLower())) {
    Write-Host "-Renderer applies to the selftest and live modes only and takes d3d10, d3d11 or d3d12. The check was not started."
    exit 4
}

$gpuGiven = $PSBoundParameters.ContainsKey('Gpu')
if ($gpuGiven -and ($Mode -ne 'live' -or -not $Gpu)) {
    Write-Host "-Gpu applies to the live mode only and takes 0 (Automatic), a menu number or a GPU's name. The check was not started."
    exit 4
}

$recordGiven = $PSBoundParameters.ContainsKey('Record')
$recordEncoders = @('x264', 'x264_lowcpu', 'amd', 'amd_hevc', 'amd_av1', 'nvenc', 'nvenc_hevc', 'nvenc_av1', 'qsv', 'qsv_av1')
if ($recordGiven -and ($Mode -ne 'live' -or $recordEncoders -notcontains $Record.ToLower())) {
    Write-Host "-Record applies to the live mode only and takes an encoder: x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv or qsv_av1. The check was not started."
    exit 4
}

if ($Preview -and $Mode -ne 'live') {
    Write-Host "-Preview applies to the live mode only. The check was not started."
    exit 4
}

if ($Fullscreen -and $Mode -ne 'live') {
    Write-Host "-Fullscreen applies to the live mode only. The check was not started."
    exit 4
}

$flowScaleGiven = $PSBoundParameters.ContainsKey('FlowScale')
if ($flowScaleGiven -and ($Mode -ne 'live' -or @(100, 50, 25) -notcontains $FlowScale)) {
    Write-Host "-FlowScale applies to the live mode only and takes 100, 50 or 25. The check was not started."
    exit 4
}

if ($Performance -and $Mode -ne 'live') {
    Write-Host "-Performance applies to the live mode only. The check was not started."
    exit 4
}

if ($SyncTest -and $Mode -ne 'live') {
    Write-Host "-SyncTest applies to the live mode only. The check was not started."
    exit 4
}

if ($Sound -and $Mode -ne 'selftest' -and $Mode -ne 'ui') {
    Write-Host "-Sound applies to the selftest and ui modes only (the live and first-run checks always have real sound). The check was not started."
    exit 4
}

# Card runs only: a live check of a window (-Window) or a game (-Game) opens no capture card.
if (($Mode -eq 'live' -and -not $windowGiven -and -not $gameGiven) -or $Mode -eq 'first-run') {
    $obs = Get-Process -Name 'obs64' -ErrorAction SilentlyContinue
    if ($obs) {
        Write-Host "OBS Studio (obs64) is running and would hold the capture card. Close OBS Studio, then run this check again. The check was not started."
        exit 4
    }
}

if (-not $Report) {
    $Report = Join-Path $Root "build\checks\$Mode-report.txt"
}
# A full path, relative to the current PowerShell location (not the process's working directory),
# so yavcu.exe never has to resolve it; its folder must exist, or the check cannot write its report.
$Report = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
$reportFolder = Split-Path -Parent $Report
if (-not (Test-Path -LiteralPath $reportFolder)) {
    New-Item -ItemType Directory -Force -Path $reportFolder | Out-Null
}
Write-Host "Report path: $Report"

$companions = @('.png', '.log', '.run1.log', '.run2.log', '.run1.png', '.run2.png', '.settings.json', '.settings.ini', '.pace.csv') |
    ForEach-Object { $Report + $_ }
foreach ($old in @($Report) + $companions) {
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Force }
}

# Windows PowerShell 5.1 passes an argument list as one command line without quoting its items, so
# every argument is quoted here, by the rules the C runtime uses to split a command line: a quote
# inside one is escaped with a backslash, and backslashes before a quote, or before the closing
# quote (a text that ends in a backslash), are doubled.
function Quote([string]$text) {
    $out = New-Object System.Text.StringBuilder
    $slashes = 0
    foreach ($c in $text.ToCharArray()) {
        if ($c -eq [char]'\') { $slashes++; continue }
        if ($c -eq [char]'"') {
            [void]$out.Append('\' * ($slashes * 2 + 1)).Append('"')
        } else {
            [void]$out.Append('\' * $slashes).Append($c)
        }
        $slashes = 0
    }
    [void]$out.Append('\' * ($slashes * 2))
    return '"' + $out.ToString() + '"'
}
# The mode's own duration in seconds: the self-test 240 (it takes about 148 to 159 with plan 10's sync section; the same as
# ctest's limit), the UI check 240 (it takes about 255 s with plan 19's Direct3D 10 steps, 233 s with plan 16's Renderer section; the limit below is this plus 120 s,
# 360 s, the same as ctest's limit),
# the first-run check two runs of 8 seconds plus their start and stop, the live check its measuring time plus its warm-up, restarts, dialog and enumeration steps.
switch ($Mode) {
    'selftest' {
        $arguments = @('--selftest', $Report); $duration = 240
        if ($rendererGiven) { $arguments += '--renderer'; $arguments += $Renderer.ToLower() }
    }
    'ui' { $arguments = @('--ui-check', $Report); $duration = 240 }
    'live' {
        $arguments = @('--live-check', $Report, [string]$Seconds)
        if ($windowGiven) { $arguments += '--window'; $arguments += $Window } # in the place of the device text (plan 21)
        elseif ($gameGiven) { $arguments += '--game'; $arguments += $Game } # an empty text: any fullscreen game (plan 22)
        elseif ($Device -or $fpsGiven) { $arguments += $Device } # an empty device text: the first device
        if ($fpsGiven) { $arguments += [string]$Fps }
        if ($frameGenGiven) { $arguments += $FrameGen.ToLower() }
        if ($displayGiven) { $arguments += [string]$Display }
        if ($filterGiven) { $arguments += $Filter.ToLower() } elseif ($targetGiven) { $arguments += 'bilinear' }
        if ($targetGiven) { $arguments += [string]$Target }
        $duration = $Seconds + 90
        if ($gpuGiven) { $arguments += '--gpu'; $arguments += $Gpu } # before --renderer (plan 23)
        if ($rendererGiven) { $arguments += '--renderer'; $arguments += $Renderer.ToLower() }
        if ($Fullscreen) { $arguments += '--fullscreen' }
        if ($flowScaleGiven) { $arguments += '--flow-scale'; $arguments += [string]$FlowScale }
        if ($Performance) { $arguments += '--performance' }
        if ($limitGiven) { $arguments += '--limit'; $arguments += [string]$Limit }
        if ($Preview) { $arguments += '--preview' }
        if ($SyncTest) { $arguments += '--sync-test'; $duration += 35 }
        if ($recordGiven) { $arguments += '--record'; $arguments += $Record.ToLower(); $duration += 40 } # last (plan 27); the start, the stop and ffprobe
    }
    'first-run' {
        $arguments = @('--first-run-check', $Report)
        if ($Device) { $arguments += $Device }
        $duration = 40
    }
}
$timeLimit = $duration + 120
$commandLine = ($arguments | ForEach-Object { Quote $_ }) -join ' '

Write-Host "Running: yavcu.exe $commandLine"
Write-Host "Time limit: $timeLimit seconds"
# Plan 22: -Sound gives the check real sound through YAVCU_CHECK_SOUND=1, for this process only; the variable is put back at once.
$soundBefore = $env:YAVCU_CHECK_SOUND
if ($Sound) { $env:YAVCU_CHECK_SOUND = '1' }
try {
    $process = Start-Process -FilePath $exe -ArgumentList $commandLine -WorkingDirectory $bin -PassThru
} finally {
    $env:YAVCU_CHECK_SOUND = $soundBefore
}
$null = $process.Handle # keeps the handle, so the exit code can be read after the process ends
if ($process.WaitForExit($timeLimit * 1000)) {
    $code = $process.ExitCode
} else {
    # Only the process this script started, by its id.
    Stop-Process -Id $process.Id -Force
    $process.WaitForExit()
    Write-Host "The check did not end within $timeLimit seconds; the script ended yavcu.exe (process $($process.Id))."
    $code = 5
}

if (Test-Path -LiteralPath $Report) {
    Write-Host "Report: $Report"
    Get-Content -LiteralPath $Report -Encoding UTF8 | ForEach-Object { Write-Host $_ }
} else {
    Write-Host "The check wrote no report at $Report."
}
foreach ($kept in $companions) {
    if (Test-Path -LiteralPath $kept) { Write-Host "Kept beside the report: $kept" }
}
Write-Host "Exit code: $code"
exit $code
