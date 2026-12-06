# Desinstala el parche Fz6 Vega: quita d3d12.dll (solo si es del parche) y la bandera de diagnóstico.
# Los registros del proxy (%TEMP%\fz6-vega-*.log) y la bitácora se conservan.
. (Join-Path $PSScriptRoot 'Comun.ps1')

Escribir '== Parche Fz6 Vega: desinstalación ==' Cyan
if (Forza-Abierto) { Fallar 'Forza Horizon 6 está abierto. Cerralo y volvé a ejecutar el desinstalador.' }
$juego = Buscar-Juego
$destino = Join-Path $juego 'd3d12.dll'
$bandera = Join-Path $juego $Bandera

if (Test-Path -LiteralPath $destino) {
    $revision = Revision-De $destino
    if (-not $revision) { Fallar "$destino no es una DLL de este parche (hash desconocido). No la borro: revisala a mano." }
    Remove-Item -LiteralPath $destino -Force
    if (Test-Path -LiteralPath $destino) { Fallar "No se pudo quitar $destino." }
    Escribir "   Quitada la revisión $revision." Green
    Anotar "Desinstalada revisión $revision de $destino"
} else {
    Escribir '   El parche no estaba instalado (no hay d3d12.dll en la carpeta del juego).'
}
if (Test-Path -LiteralPath $bandera) { Remove-Item -LiteralPath $bandera -Force; Escribir '   Quitada la bandera de diagnóstico.' }
if (Test-Path -LiteralPath (Join-Path $juego 'dxgi.dll')) { Escribir '   AVISO: hay una dxgi.dll en la carpeta del juego que no es de este parche; no la toqué.' Yellow }
if (Test-Path -LiteralPath $EstadoJson) { Remove-Item -LiteralPath $EstadoJson -Force }

Escribir ''; Escribir 'Listo. Forza Horizon 6 queda como lo instaló la Store (sin parche).' Green
Escribir 'Nota: sin el parche, la Radeon Vega no ejecuta este juego (error FHE11 al iniciar).'
