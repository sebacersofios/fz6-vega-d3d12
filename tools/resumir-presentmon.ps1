# Resume las grabaciones de PresentMon (FPS, 1 % y 0,1 % lows, tiempos por cuadro, GPU busy) y las
# cruza con los sensores ADL (reloj, potencia y temperatura de la GPU) del mismo intervalo.
# Uso: .\resumir-presentmon.ps1 -Carpeta <carpeta de la sesión>
param([Parameter(Mandatory)][string]$Carpeta)
$ErrorActionPreference = 'Stop'
$inv = [Globalization.CultureInfo]::InvariantCulture

function Percentil([double[]]$ordenado, [double]$p) {
    if ($ordenado.Count -eq 0) { return [double]::NaN }
    $i = [Math]::Min($ordenado.Count - 1, [Math]::Max(0, [int][Math]::Ceiling($p / 100 * $ordenado.Count) - 1))
    return $ordenado[$i]
}
function Columna($fila, [string[]]$nombres) { foreach ($n in $nombres) { if ($fila.PSObject.Properties[$n]) { return $n } }; return $null }
function Fecha([string]$s) {
    # PresentMon --date_time: "2026-12-06 19:30:28.123456789" (se recorta a 7 decimales)
    if ($s -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)(\.\d+)?') {
        $frac = if ($Matches[2]) { $Matches[2].PadRight(8, '0').Substring(0, 8) } else { '.0000000' }
        return [datetime]::ParseExact($Matches[1] + $frac, 'yyyy-MM-dd HH:mm:ss.fffffff', $inv)
    }
    return $null
}

$sensores = @()
$csvSensores = Join-Path $Carpeta 'sensores.csv'
if (Test-Path $csvSensores) { $sensores = Import-Csv $csvSensores | ForEach-Object { $_ | Add-Member -PassThru NoteProperty T ([datetime]::ParseExact($_.fecha, 'o', $inv)) } }

$salida = @()
$tabla = @()
function Segmentos($filas) {
    $cT = Columna $filas[0] @('CPUStartTime')
    if (-not $cT -or -not (Fecha $filas[0].$cT)) { return ,@(,$filas) }
    $seg = @(); $actual = New-Object System.Collections.ArrayList; $prev = $null
    foreach ($r in $filas) { $t = Fecha $r.$cT; if ($prev -and ($t - $prev).TotalSeconds -gt 3) { $seg += ,@($actual); $actual = New-Object System.Collections.ArrayList }; [void]$actual.Add($r); $prev = $t }
    $seg += ,@($actual); return ,$seg
}
# marcas.csv (etiqueta,inicio,fin en ISO 8601): si existe, cada corrida se recorta de la grabación continua
# por esas marcas de tiempo, en lugar de separar por huecos (para cuando no se usa la tecla rápida).
$csvMarcas = Join-Path $Carpeta 'marcas.csv'
$marcas = if (Test-Path $csvMarcas) { @(Import-Csv $csvMarcas | Where-Object { $_.fin } | ForEach-Object {
    [pscustomobject]@{ Etiqueta = $_.etiqueta; Ini = [datetime]::Parse($_.inicio, $inv); Fin = [datetime]::Parse($_.fin, $inv) } }) } else { @() }
$grabaciones = foreach ($f in Get-ChildItem $Carpeta -Filter 'presentmon*.csv' | Sort-Object LastWriteTime) {
    $todas = @(Import-Csv $f.FullName | Where-Object { $_.Application -match 'forzahorizon6' })
    if ($todas.Count -eq 0) { continue }
    if ($marcas.Count -gt 0) {
        $cT = Columna $todas[0] @('CPUStartTime')
        foreach ($m in $marcas) {
            $s = @($todas | Where-Object { $t = Fecha $_.$cT; $t -ge $m.Ini -and $t -le $m.Fin })
            if ($s.Count -gt 0) { [pscustomobject]@{ Nombre = $m.Etiqueta; Filas = $s } }
        }
        continue
    }
    $n = 0; foreach ($s in (Segmentos $todas)) { $n++; [pscustomobject]@{ Nombre = "$($f.BaseName)#$n"; Filas = $s } }
}
foreach ($g in $grabaciones) {
    $filas = @($g.Filas); $f = [pscustomobject]@{ Name = $g.Nombre }
    if ($filas.Count -lt 30) { $salida += "$($f.Name): solo $($filas.Count) cuadros del juego; se omite."; continue }
    $cFrame = Columna $filas[0] @('FrameTime', 'MsBetweenPresents')
    $cGpu = Columna $filas[0] @('GPUBusy', 'MsGPUBusy', 'MsGPUActive')
    $cDisp = Columna $filas[0] @('DisplayedTime', 'MsBetweenDisplayChange')
    $cT = Columna $filas[0] @('CPUStartTime', 'TimeInSeconds')
    $ft = @($filas | ForEach-Object { [double]::Parse($_.$cFrame, $inv) } | Where-Object { $_ -gt 0 })
    $orden = [double[]]($ft | Sort-Object)
    $total = ($ft | Measure-Object -Sum).Sum
    $fps = $ft.Count / ($total / 1000)
    # "x % low" = FPS promedio del x % de cuadros más lentos; también se informa el percentil.
    $peor1 = $orden[[int]($orden.Count * 0.99)..($orden.Count - 1)]
    $peor01 = $orden[[int]($orden.Count * 0.999)..($orden.Count - 1)]
    $low1 = 1000 / (($peor1 | Measure-Object -Average).Average)
    $low01 = 1000 / (($peor01 | Measure-Object -Average).Average)
    $media = $total / $ft.Count
    $desv = [Math]::Sqrt((($ft | ForEach-Object { ($_ - $media) * ($_ - $media) } | Measure-Object -Sum).Sum) / $ft.Count)
    $tirones = @($ft | Where-Object { $_ -gt 2 * (Percentil $orden 50) }).Count
    $linea = "{0}: {1} cuadros, {2:N1} s | FPS prom {3:N1} | 1 % low {4:N1} | 0,1 % low {5:N1} | cuadro: mediana {6:N1} ms, p99 {7:N1}, p99,9 {8:N1}, máx {9:N1}, desv {10:N1} | tirones (>2x mediana): {11}" -f `
        $f.Name, $ft.Count, ($total / 1000), $fps, $low1, $low01, (Percentil $orden 50), (Percentil $orden 99), (Percentil $orden 99.9), $orden[-1], $desv, $tirones
    $fila = [ordered]@{ Grabacion = $f.Name; Cuadros = $ft.Count; Segundos = [Math]::Round($total / 1000, 1); FPS = [Math]::Round($fps, 1)
        Low1 = [Math]::Round($low1, 1); Low01 = [Math]::Round($low01, 1); CuadroMed = [Math]::Round((Percentil $orden 50), 2)
        CuadroP99 = [Math]::Round((Percentil $orden 99), 1); CuadroP999 = [Math]::Round((Percentil $orden 99.9), 1); Tirones = $tirones }
    # Costo de renderizado frente a espera: GPU busy = trabajo real de la GPU en el cuadro; CPU busy = trabajo
    # de la CPU hasta el Present. La diferencia con el tiempo de cuadro es espera (VSync/límite o la otra unidad).
    $val = { param($c) [double[]]($filas | ForEach-Object { $x = 0.0; if ([double]::TryParse($_.$c, [Globalization.NumberStyles]::Float, $inv, [ref]$x)) { $x } } | Sort-Object) }
    $cCpuB = Columna $filas[0] @('CPUBusy', 'MsCPUBusy'); $cCpuW = Columna $filas[0] @('CPUWait', 'MsCPUWait'); $cGpuW = Columna $filas[0] @('GPUWait', 'MsGPUWait')
    $cLat = Columna $filas[0] @('DisplayLatency', 'MsUntilDisplayed')
    if ($cGpu) {
        $gb = & $val $cGpu; $gbm = Percentil $gb 50
        $fila.GPUBusyMed = [Math]::Round($gbm, 2); $fila.GPUBusyP99 = [Math]::Round((Percentil $gb 99), 1)
        $fila.GPUOciosaMed = [Math]::Round((Percentil $orden 50) - $gbm, 2)
        $linea += " | GPU busy mediana {0:N1} ms, p99 {1:N1} ({2:N0} % del cuadro; GPU ociosa {3:N1} ms/cuadro)" -f $gbm, (Percentil $gb 99), (100 * $gbm / (Percentil $orden 50)), $fila.GPUOciosaMed
    }
    if ($cCpuB) {
        $cb = & $val $cCpuB; $fila.CPUBusyMed = [Math]::Round((Percentil $cb 50), 2)
        $linea += " | CPU busy mediana {0:N1} ms" -f (Percentil $cb 50)
        if ($cCpuW) { $fila.CPUWaitMed = [Math]::Round((Percentil (& $val $cCpuW) 50), 2); $linea += ", CPU wait {0:N1} ms" -f $fila.CPUWaitMed }
    }
    if ($cGpu -and $cCpuB) {
        # Estimación: sin VSync ni límite, el cuadro duraría lo que la unidad más lenta (no medido directamente).
        $lim = [Math]::Max($gbm, (Percentil $cb 50)); $fila.FPSPotencial = [Math]::Round(1000 / $lim, 1)
        $fila.Limitante = if ($gbm -ge (Percentil $cb 50)) { 'GPU' } else { 'CPU' }
        $linea += " | FPS potencial sin espera ~{0:N1} (limita la {1})" -f $fila.FPSPotencial, $fila.Limitante
    }
    if ($cLat) { $fila.LatenciaMed = [Math]::Round((Percentil (& $val $cLat) 50), 1); $linea += " | latencia a pantalla {0:N1} ms" -f $fila.LatenciaMed }
    if ($cDisp) { $fila.NoMostrados = @($filas | Where-Object { $_.$cDisp -eq 'NA' }).Count; $linea += " | no mostrados: {0}" -f $fila.NoMostrados }
    $info = $filas[0]
    foreach ($c in 'PresentMode', 'SyncInterval', 'AllowsTearing') { if ($info.PSObject.Properties[$c]) { $linea += " | $c=$($info.$c)"; $fila[$c] = $info.$c } }
    $t0 = if ($cT) { Fecha $filas[0].$cT }; $t1 = if ($cT) { Fecha $filas[-1].$cT }
    if ($sensores.Count -and $t0 -and $t1) {
        $s = @($sensores | Where-Object { $_.T -ge $t0 -and $_.T -le $t1 })
        if ($s.Count) {
            $med = { param($c) $v = [double[]]($s | ForEach-Object { [double]$_.$c } | Sort-Object); Percentil $v 50 }
            $max = { param($c) ($s | ForEach-Object { [double]$_.$c } | Measure-Object -Maximum).Maximum }
            $fila.GPUMHz = & $med 'gfx_mhz'; $fila.ActGPU = & $med 'act_gfx_pct'; $fila.ChipW = & $med 'asic_w'; $fila.GfxW = & $med 'gfx_w'
            $fila.TempGPUIni = [double]$s[0].temp_gfx_c; $fila.TempGPUMax = & $max 'temp_gfx_c'; $fila.CPUMHz = & $med 'cpu_mhz'
            $linea += " | GPU {0:N0} MHz (mín {1:N0}), actividad {2:N0} %, chip {3:N0} W, GPU {4:N0} W, temp GPU {5:N0}→{6:N0} °C, CPU {7:N0} MHz ({8} muestras)" -f `
                $fila.GPUMHz, ($s | ForEach-Object { [double]$_.gfx_mhz } | Measure-Object -Minimum).Minimum, $fila.ActGPU, $fila.ChipW, $fila.GfxW, $fila.TempGPUIni, $fila.TempGPUMax, $fila.CPUMHz, $s.Count
        }
    }
    # Configuración vigente al empezar la grabación (respaldos config-*.xml de la sesión): registro de calidad visual.
    if ($t0) {
        $cfg = Get-ChildItem $Carpeta -Filter 'config-*.xml' | ForEach-Object {
            $h = if ($_.BaseName -eq 'config-inicial') { [datetime]::MinValue } else { $t0.Date.Add([TimeSpan]::ParseExact($_.BaseName.Substring(7), 'hhmmss', $inv)) }
            [pscustomobject]@{ Archivo = $_; Hora = $h } } | Where-Object { $_.Hora -le $t0 } | Sort-Object Hora | Select-Object -Last 1
        if ($cfg) {
            $x = [xml](Get-Content $cfg.Archivo.FullName -Raw)
            $sel = @{}; foreach ($o in $x.UserConfig.selections.option) { $sel[$o.id] = $o.value }
            $set = $x.UserConfig.settings
            $fila.Config = $cfg.Archivo.Name; $fila.Resolucion = "$($set.ResolutionWidth.value)x$($set.ResolutionHeight.value)"; $fila.PresentInterval = $set.PresentInterval.value
            foreach ($k in 'ResolutionScaling', 'FSR3Mode', 'XeSSMode', 'TAA', 'FSR3AA', 'VSync', 'FrameRate', 'UseDynamicOptimization', 'ShadowQuality', 'ShaderQuality', 'GeometryQuality', 'ReflectionQuality', 'SSRQuality', 'VolumetricFogQuality', 'MotionBlurQuality', 'EnvStreamingTex', 'CarLOD') { $fila[$k] = $sel[$k] }
            $linea += " | config {0}: {1}, PresentInterval={2}, escala={3}, FSR3={4}, XeSS={5}, TAA={6}, VSync={7}, límite={8}, sombras={9}, shaders={10}, geometría={11}" -f `
                $cfg.Archivo.Name, $fila.Resolucion, $fila.PresentInterval, $sel.ResolutionScaling, $sel.FSR3Mode, $sel.XeSSMode, $sel.TAA, $sel.VSync, $sel.FrameRate, $sel.ShadowQuality, $sel.ShaderQuality, $sel.GeometryQuality
        }
        $caps = @(Get-ChildItem $Carpeta -Filter 'captura-*' | Where-Object { $_.LastWriteTime -ge $t0.AddSeconds(-60) -and $_.LastWriteTime -le $t1.AddSeconds(60) })
        if ($caps.Count) { $fila.Capturas = ($caps.Name -join ';'); $linea += " | capturas: $($fila.Capturas)" }
    }
    $script:tabla += [pscustomobject]$fila
    $salida += $linea
}
$salida
$salida | Set-Content -LiteralPath (Join-Path $Carpeta 'resumen.txt') -Encoding UTF8
if ($tabla.Count) { $tabla | Export-Csv -LiteralPath (Join-Path $Carpeta 'resumen.csv') -NoTypeInformation -Encoding UTF8 }
