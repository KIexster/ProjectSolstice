@echo off
rem Project Solstice: undoes every installation, returning the runtime that was there before.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Solstice.ps1" -Uninstall %*
echo.
pause
