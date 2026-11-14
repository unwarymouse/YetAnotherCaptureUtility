# Runs one check of yavcu.exe, waits for it, prints its report and returns its exit code.
#
#   scripts\run-check.ps1 -Mode selftest  [-Report path]
#   scripts\run-check.ps1 -Mode ui        [-Report path]
#   scripts\run-check.ps1 -Mode live      [-Seconds n] [-Device text] [-Report path]
#   scripts\run-check.ps1 -Mode first-run [-Device text] [-Report path]
#
# yavcu.exe is a GUI program: started from a console it returns at once and prints nothing, so this
# script starts it and waits. The live and first-run checks open the capture card; they are refused
# while OBS Studio (obs64) is running, which would hold the card. This script never starts or stops
# OBS Studio.
#
# Exit code: the check's own (0 passed, 1 failed, 2 wrong arguments, 3 a stop() watchdog fired),
# or 4 when the script refused to start the check.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('selftest', 'ui', 'live', 'first-run')]
    [string]$Mode,
    [int]$Seconds = 60,
    [string]$Device = '',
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

if ($Mode -eq 'live' -or $Mode -eq 'first-run') {
    $obs = Get-Process -Name 'obs64' -ErrorAction SilentlyContinue
    if ($obs) {
        Write-Host "OBS Studio (obs64) is running and would hold the capture card. Close OBS Studio, then run this check again. The check was not started."
        exit 4
    }
}

if (-not $Report) {
    $folder = Join-Path $Root 'build\checks'
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $Report = Join-Path $folder "$Mode-report.txt"
}
# Relative to the current PowerShell location (not the process's working directory).
$Report = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)

# Windows PowerShell 5.1 passes an argument list as one command line without quoting its items, so
# every argument is quoted here (a quote inside one is escaped with a backslash).
function Quote([string]$text) {
    return '"' + $text.Replace('"', '\"') + '"'
}
switch ($Mode) {
    'selftest' { $arguments = @('--selftest', $Report) }
    'ui' { $arguments = @('--ui-check', $Report) }
    'live' {
        $arguments = @('--live-check', $Report, [string]$Seconds)
        if ($Device) { $arguments += $Device }
    }
    'first-run' {
        $arguments = @('--first-run-check', $Report)
        if ($Device) { $arguments += $Device }
    }
}
$commandLine = ($arguments | ForEach-Object { Quote $_ }) -join ' '

Write-Host "Running: yavcu.exe $commandLine"
$process = Start-Process -FilePath $exe -ArgumentList $commandLine -WorkingDirectory $bin -PassThru
$null = $process.Handle # keeps the handle, so the exit code can be read after the process ends
$process.WaitForExit()
$code = $process.ExitCode

if (Test-Path $Report) {
    Write-Host "Report: $Report"
    Get-Content -Path $Report -Encoding UTF8 | ForEach-Object { Write-Host $_ }
} else {
    Write-Host "The check wrote no report at $Report."
}
foreach ($kept in @("$Report.png", "$Report.log")) {
    if (Test-Path $kept) { Write-Host "Kept beside the report: $kept" }
}
Write-Host "Exit code: $code"
exit $code
