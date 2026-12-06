@echo off
rem Comprueba la version del juego y el parche, y si todo esta en orden abre Forza Horizon 6
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Comprobar.ps1" -Iniciar %*
if errorlevel 1 pause
