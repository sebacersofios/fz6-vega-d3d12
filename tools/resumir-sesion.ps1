# Resume muestras.csv de monitor-pasivo.ps1: promedio, mínimo, percentiles y máximo por columna,
# y la serie por minuto de las columnas principales.
param([Parameter(Mandatory)][string]$Carpeta, [int]$DescartarSegundos = 0)
$filas = @(Import-Csv -LiteralPath (Join-Path $Carpeta 'muestras.csv') -Encoding UTF8)
$filas = @($filas | Where-Object { [int]$_.segundos -ge $DescartarSegundos })
$inv = [Globalization.CultureInfo]::InvariantCulture
function Num($v) { $d = 0.0; if ([double]::TryParse(($v -replace ',', '.'), [Globalization.NumberStyles]::Float, $inv, [ref]$d)) { $d } else { $null } }
"Muestras: $($filas.Count)  ($($filas[0].hora) a $($filas[-1].hora)), descartando los primeros $DescartarSegundos s"
"{0,-26} {1,9} {2,9} {3,9} {4,9} {5,9}" -f 'columna', 'prom', 'min', 'p50', 'p95', 'max'
foreach ($c in $filas[0].PSObject.Properties.Name) {
    if ($c -in 'hora', 'segmento') { continue }
    $v = @($filas | ForEach-Object { Num $_.$c } | Where-Object { $_ -ne $null } | Sort-Object)
    if (-not $v.Count) { "{0,-26} {1}" -f $c, (($filas | Select-Object -ExpandProperty $c -Unique) -join ',') ; continue }
    $p = { param($q) $v[[math]::Min($v.Count - 1, [int]($q * $v.Count))] }
    "{0,-26} {1,9:N1} {2,9:N1} {3,9:N1} {4,9:N1} {5,9:N1}" -f $c, ($v | Measure-Object -Average).Average, $v[0], (& $p 0.5), (& $p 0.95), $v[-1]
}
''
'Por minuto: min | CPU juego | núcleo máx | MHz | GPU3D juego | GPU3D total | RAM juego | compartida juego | RAM libre | CPUZ °C | líneas log'
$filas | Group-Object { [int]([int]$_.segundos / 60) } | ForEach-Object {
    $g = $_.Group
    $m = { param($c) ($g | ForEach-Object { Num $_.$c } | Measure-Object -Average).Average }
    "{0,3} | {1,5:N1} | {2,5:N0} | {3,5:N0} | {4,5:N0} | {5,5:N0} | {6,6:N0} | {7,6:N0} | {8,6:N0} | {9,5:N1} | {10,7:N0}" -f $_.Name, (& $m cpu_juego_pct), (& $m cpu_nucleo_max_pct), (& $m cpu_mhz_efectivos), (& $m gpu_3d_juego_pct), (& $m gpu_3d_total_pct), (& $m ram_juego_mb), (& $m compartida_juego_mb), (& $m ram_libre_mb), (& $m temp_cpuz_c), (($g | ForEach-Object { Num $_.log_lineas_nuevas } | Measure-Object -Sum).Sum)
}
