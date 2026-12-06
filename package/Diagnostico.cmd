@echo off
rem Registro detallado del proxy. Opciones: -Activar -Desactivar
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Diagnostico.ps1" %*
echo.
pause
