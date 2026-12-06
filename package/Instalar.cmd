@echo off
rem Instala el parche Fz6 Vega. Opciones: -Revision 7n^|7o -Diagnostico -Forzar
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Instalar.ps1" %*
echo.
pause
