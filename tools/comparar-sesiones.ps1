# Compara dos sesiones de monitor-pasivo.ps1 (por ejemplo 7n contra 7o).
# Usa bloques de 1 minuto como unidad (las muestras de 5 s están autocorrelacionadas): para cada
# métrica informa media por bloque, desvío entre bloques, error estándar y la diferencia en
# unidades de error estándar combinado. |z| < 2 = dentro de la variabilidad de la medición.
param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B,
      [string]$NombreA = 'A', [string]$NombreB = 'B', [int]$DescartarSegundos = 150)
$inv = [Globalization.CultureInfo]::InvariantCulture
function Num($v) { $d = 0.0; if ([double]::TryParse(($v -replace ',', '.'), [Globalization.NumberStyles]::Float, $inv, [ref]$d)) { $d } else { $null } }
function Bloques($carpeta, $col) {
    $f = @(Import-Csv -LiteralPath (Join-Path $carpeta 'muestras.csv') -Encoding UTF8 | Where-Object { [int]$_.segundos -ge $DescartarSegundos -and $_.segmento -eq '1' })
    @($f | Group-Object { [int]([int]$_.segundos / 60) } | Where-Object { $_.Count -ge 6 } | ForEach-Object {
        ($_.Group | ForEach-Object { Num $_.$col } | Measure-Object -Average).Average })
}
function Est($v) {
    $n = $v.Count; $m = ($v | Measure-Object -Average).Average
    $sd = if ($n -gt 1) { [math]::Sqrt((($v | ForEach-Object { ($_ - $m) * ($_ - $m) } | Measure-Object -Sum).Sum) / ($n - 1)) } else { 0 }
    [pscustomobject]@{ n = $n; media = $m; sd = $sd; se = if ($n) { $sd / [math]::Sqrt($n) } else { 0 } }
}
"Bloques de 1 min (descartando los primeros $DescartarSegundos s). z = diferencia / error estándar combinado."
"{0,-22} {1,18} {2,18} {3,9} {4,7}" -f 'métrica', "$NombreA media±sd", "$NombreB media±sd", 'dif', 'z'
foreach ($c in 'cpu_juego_pct', 'cpu_nucleo_max_pct', 'cpu_sistema_pct', 'cpu_mhz_efectivos', 'gpu_3d_juego_pct', 'gpu_copia_juego_pct',
               'ram_juego_mb', 'compartida_juego_mb', 'vram_dedicada_juego_mb', 'ram_libre_mb', 'paginas_leidas_s', 'temp_cpuz_c') {
    $ea = Est (Bloques $A $c); $eb = Est (Bloques $B $c)
    $se = [math]::Sqrt($ea.se * $ea.se + $eb.se * $eb.se); $dif = $eb.media - $ea.media
    $z = if ($se -gt 0) { $dif / $se } else { 0 }
    "{0,-22} {1,10:N1}±{2,-7:N1} {3,10:N1}±{4,-7:N1} {5,9:N1} {6,7:N2}" -f $c, $ea.media, $ea.sd, $eb.media, $eb.sd, $dif, $z
}
foreach ($par in @(@($NombreA, $A), @($NombreB, $B))) {
    $f = @(Import-Csv -LiteralPath (Join-Path $par[1] 'muestras.csv') -Encoding UTF8 | Where-Object { [int]$_.segundos -ge $DescartarSegundos -and $_.segmento -eq '1' })
    $n = $f.Count
    $picoNucleo = @($f | Where-Object { (Num $_.cpu_nucleo_max_pct) -ge 90 }).Count
    $picoDisco = @($f | Where-Object { (Num $_.paginas_leidas_s) -ge 400 }).Count
    $gpuBaja = @($f | Where-Object { (Num $_.gpu_3d_juego_pct) -lt 85 }).Count
    $noResp = @($f | Where-Object { $_.responde -ne 'True' }).Count
    "{0}: {1} muestras; núcleo >= 90 %: {2} ({3:P1}); lectura de páginas >= 400/s: {4} ({5:P1}); GPU 3D < 85 %: {6} ({7:P1}); sin respuesta: {8}" -f $par[0], $n, $picoNucleo, ($picoNucleo / $n), $picoDisco, ($picoDisco / $n), $gpuBaja, ($gpuBaja / $n), $noResp
}
