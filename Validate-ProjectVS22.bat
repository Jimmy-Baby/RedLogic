@echo off
setlocal

if "%~1"=="" (
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\ValidateProject.ps1" -Configuration Debug
) else (
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\ValidateProject.ps1" %*
)

exit /b %ERRORLEVEL%
