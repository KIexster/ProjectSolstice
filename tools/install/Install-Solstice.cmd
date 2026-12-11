@echo off
rem Project Solstice: installs this release. Close Destiny 2 first.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Solstice.ps1" %*
echo.
pause
