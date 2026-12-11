@echo off
rem Project Rising: installs this release. Close Destiny 2 first.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Rising.ps1" %*
echo.
pause
