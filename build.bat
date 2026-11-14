@echo off
rem Builds and tests the app. The OBS engine must have been built once with:
rem   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1
rem   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1" %*
