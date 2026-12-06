@echo off
rem Estado del parche y deteccion de actualizaciones del juego. Opciones: -Iniciar -LimpiarRegistros
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Comprobar.ps1" %*
echo.
pause
