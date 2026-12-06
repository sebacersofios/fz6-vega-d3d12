@echo off
rem Mide CPU, RAM, GPU y estabilidad de Forza. Opciones: -Minutos 10 -Intervalo 2 -Etiqueta texto
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Medir-Rendimiento.ps1" %*
echo.
pause
