@echo off
rem Monitoreo pasivo de una partida (CPU, GPU, RAM, memoria compartida, temperaturas, estabilidad, traductor).
rem Opciones: -Etiqueta "7n ruta costera" -Intervalo 5
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Monitor-Pasivo.ps1" -EsperaReinicioMin 1 %*
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$d = Get-ChildItem ([Environment]::GetFolderPath('MyDocuments') + '\Fz6Vega\sesiones') -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if ($d -and (Test-Path (Join-Path $d.FullName 'muestras.csv'))) { & '%~dp0scripts\Resumir-Sesion.ps1' -Carpeta $d.FullName -DescartarSegundos 150 | Tee-Object -FilePath (Join-Path $d.FullName 'resumen-en-juego.txt') }"
echo.
pause
