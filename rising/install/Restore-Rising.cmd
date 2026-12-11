@echo off
rem Project Rising: undoes the latest installation or update.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-Rising.ps1" -Restore %*
echo.
pause
