@echo off
rem Quita el parche Fz6 Vega de la carpeta del juego
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Desinstalar.ps1" %*
echo.
pause
