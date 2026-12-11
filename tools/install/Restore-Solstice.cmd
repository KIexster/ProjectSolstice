@echo off
rem Project Solstice: undoes the latest installation or update.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Solstice.ps1" -Restore %*
echo.
pause
