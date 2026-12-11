@echo off
rem Project Rising: updates an existing installation. Saves, mods and settings are kept.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Rising.ps1" -Update %*
echo.
pause
