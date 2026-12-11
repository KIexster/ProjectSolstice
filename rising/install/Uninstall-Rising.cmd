@echo off
rem Project Rising: undoes every installation, returning the runtime that was there before.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Rising.ps1" -Uninstall %*
echo.
pause
