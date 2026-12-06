# Activa o desactiva el registro detallado del proxy (revisiones con nivel seleccionable).
# Uso: Diagnostico.cmd -Activar | -Desactivar      (sin parámetros: muestra el estado)
# El nivel se lee al iniciar Forza: cerrá el juego antes de cambiarlo.
param([switch]$Activar, [switch]$Desactivar)
. (Join-Path $PSScriptRoot 'Comun.ps1')

$juego = Buscar-Juego
$bandera = Join-Path $juego $Bandera
$instalada = Revision-De (Join-Path $juego 'd3d12.dll')
if ($instalada -and -not $Config.revisiones.$instalada.diagnosticoSeleccionable) {
    Escribir "La revisión instalada ($instalada) siempre registra en modo detallado; este ajuste no la afecta." Yellow
}
if ($Activar -or $Desactivar) {
    if (Forza-Abierto) { Fallar 'Cerrá Forza Horizon 6 antes de cambiar el nivel de registro.' }
    if ($Activar) {
        Set-Content -LiteralPath $bandera -Value 'Registro detallado del parche Fz6 Vega. Borrar este archivo (o Diagnostico.cmd -Desactivar) para volver al modo normal.' -Encoding UTF8
        Anotar 'Registro detallado activado'
    } elseif (Test-Path -LiteralPath $bandera) { Remove-Item -LiteralPath $bandera -Force; Anotar 'Registro detallado desactivado' }
}
Escribir ("Registro del proxy: {0}" -f $(if (Test-Path -LiteralPath $bandera) { 'DETALLADO (más lento)' } else { 'normal' })) Cyan
Escribir "Los registros se guardan en $([IO.Path]::GetTempPath())fz6-vega-<PID>.log"
