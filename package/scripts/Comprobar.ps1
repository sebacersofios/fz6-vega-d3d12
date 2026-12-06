# Estado del parche y detección de actualizaciones del juego.
# Uso: Comprobar.cmd [-Iniciar] [-LimpiarRegistros [-Dias 14]]
#   -Iniciar           si todo está en orden, abre Forza Horizon 6 (igual que desde la app Xbox)
#   -LimpiarRegistros  borra registros del proxy (%TEMP%\fz6-vega-*.log) más viejos que -Dias
param([switch]$Iniciar, [switch]$LimpiarRegistros, [int]$Dias = 14)
. (Join-Path $PSScriptRoot 'Comun.ps1')

Escribir '== Parche Fz6 Vega: comprobación ==' Cyan
$juego = Buscar-Juego
$destino = Join-Path $juego 'd3d12.dll'
$instalada = Revision-De $destino
$estado = Leer-Estado
$huella = Leer-Huella $juego
$diferencias = Comparar-Huella $huella
$problemas = 0

Escribir "   Juego: Forza Horizon 6 $($huella.versionManifiesto) en $juego"
if ($diferencias.Count) {
    Escribir '   VERSIÓN NO VALIDADA: el juego cambió respecto de la versión probada con el parche.' Yellow
    $diferencias | ForEach-Object { Escribir "   - $_" Yellow }
} else { Escribir "   Versión validada con el parche." Green }

if ($instalada) {
    Escribir "   Parche: instalado, revisión $instalada ($($Config.revisiones.$instalada.estado))." Green
    if ($estado -and $estado.huellaJuego -and $estado.huellaJuego.versionManifiesto -ne $huella.versionManifiesto) {
        Escribir "   El juego se ACTUALIZÓ después de instalar el parche ($($estado.huellaJuego.versionManifiesto) -> $($huella.versionManifiesto))." Yellow
    }
    $diag = Test-Path -LiteralPath (Join-Path $juego $Bandera)
    Escribir ("   Registro: {0}" -f $(if ($Config.revisiones.$instalada.diagnosticoSeleccionable) { if ($diag) { 'DETALLADO (más lento)' } else { 'normal' } } else { 'detallado (fijo en esta revisión)' }))
} elseif (Test-Path -LiteralPath $destino) {
    Escribir "   Hay una d3d12.dll en la carpeta del juego que NO es de este parche." Red; $problemas++
} else {
    Escribir '   Parche: no instalado.'
}

# Smart App Control: solo se informa; nunca se modifica.
try {
    $sac = (Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' -Name VerifiedAndReputablePolicyState -ErrorAction Stop).VerifiedAndReputablePolicyState
    Escribir ("   Smart App Control: {0}" -f $(switch ($sac) { 0 { 'desactivado' } 1 { 'activado' } 2 { 'en evaluación' } default { $sac } }))
} catch { }
if ($instalada) {
    $carga = Probar-Carga $destino
    Escribir "   Prueba de carga de la DLL instalada: $(Texto-Carga $carga)" $(if ($carga) { 'Red' } else { 'Green' })
    if ($carga) {
        $problemas++
        if ($carga -eq 4551) {
            Escribir '   Con Smart App Control activo, Forza no va a iniciar con esta revisión. Opciones: desactivar' Yellow
            Escribir '   Smart App Control a mano mientras jugás, o instalar la 7n (Instalar.cmd -Revision 7n).' Yellow
        }
    }
}

# Último registro del proxy.
$registros = @(Get-ChildItem -Path (Join-Path ([IO.Path]::GetTempPath()) 'fz6-vega-*.log') -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending)
if ($registros.Count) {
    $ultimo = $registros[0]
    $rechazos = @(Select-String -LiteralPath $ultimo.FullName -Pattern 'rejected' -SimpleMatch).Count
    $tam = '{0:N1} MB' -f (($registros | Measure-Object Length -Sum).Sum / 1MB)
    Escribir "   Último registro del proxy: $($ultimo.Name) ($('{0:yyyy-MM-dd HH:mm}' -f $ultimo.LastWriteTime)), líneas con rechazo: $rechazos"
    Escribir "   Registros acumulados: $($registros.Count) archivo(s), $tam en $([IO.Path]::GetTempPath())"
    if ($rechazos) { Escribir '   El último inicio terminó con barreras rechazadas: ver ese registro (buscar "rejected").' Yellow }
    if ($LimpiarRegistros) {
        $viejos = @($registros | Where-Object { $_.LastWriteTime -lt (Get-Date).AddDays(-$Dias) })
        $viejos | Remove-Item -Force
        Escribir "   Borrados $($viejos.Count) registro(s) con más de $Dias días."
    }
}

if ($instalada -and $diferencias.Count) {
    Escribir ''
    Escribir '   Recomendación: desinstalá el parche (Desinstalar.cmd) hasta validar esta versión del juego.' Yellow
    if (Confirmar '   ¿Desinstalar el parche ahora?') { & (Join-Path $PSScriptRoot 'Desinstalar.ps1'); return }
    $problemas++
}

if ($Iniciar) {
    if ($problemas -or ($diferencias.Count -and -not $instalada)) {
        if (-not (Confirmar '   Hay advertencias. ¿Iniciar Forza igual?')) { return }
    }
    if (-not $instalada) { Escribir '   Aviso: el parche no está instalado; en la Radeon Vega el juego no va a iniciar.' Yellow }
    Anotar "Inicio de Forza desde Comprobar (revisión=$instalada, juego=$($huella.versionManifiesto))"
    Start-Process -FilePath (Join-Path $env:windir 'explorer.exe') -ArgumentList "shell:AppsFolder\$Aumid"
    Escribir '   Forza Horizon 6 iniciado.' Green
}
