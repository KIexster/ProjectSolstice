@echo off
rem Project Solstice: updates an existing installation. Saves, mods and settings are kept.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Solstice.ps1" -Update %*
echo.
pause
