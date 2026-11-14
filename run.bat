@echo off
if not exist "%~dp0dist\bin\64bit\yavcu.exe" (
    echo yavcu.exe was not found. Run build.bat first.
    exit /b 1
)
start "" "%~dp0dist\bin\64bit\yavcu.exe" %*
