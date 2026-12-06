# Monitoreo pasivo de una sesión de Forza Horizon 6 con el parche Fz6 Vega.
# Solo lee contadores de Windows, eventos y el registro del proxy: no toca el juego, los controles,
# la configuración ni las protecciones. Corre con prioridad baja.
# Uso: powershell -ExecutionPolicy Bypass -File monitor-pasivo.ps1 -Salida <carpeta> [-Intervalo 5]
param(
    [string]$Salida = '',             # por defecto Documentos\Fz6Vega\sesiones\sesion-<fecha>[-<etiqueta>]
    [string]$Etiqueta = '',
    [double]$Intervalo = 5,
    [double]$EsperaInicialMin = 90,   # cuánto esperar a que se abra el juego
    [double]$EsperaReinicioMin = 5,   # si el juego se cierra, cuánto esperar un nuevo inicio
    [double]$MaximoHoras = 6,
    [string]$Proceso = 'forzahorizon6'
)
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'BelowNormal'
if (-not $Salida) {
    $nombre = 'sesion-{0:yyyyMMdd-HHmmss}' -f (Get-Date)
    if ($Etiqueta) { $nombre += '-' + ($Etiqueta -replace '[^\w\-]+', '_') }
    $Salida = Join-Path ([Environment]::GetFolderPath('MyDocuments')) "Fz6Vega\sesiones\$nombre"
}
Write-Host "Monitoreo pasivo. Evidencia en: $Salida" -ForegroundColor Cyan
Write-Host 'Abrí Forza cuando quieras. Al cerrar el juego, el monitoreo termina solo.' -ForegroundColor Cyan
New-Item -ItemType Directory -Path $Salida -Force | Out-Null
$csv = Join-Path $Salida 'muestras.csv'
$estadoTxt = Join-Path $Salida 'estado.txt'
$eventosTxt = Join-Path $Salida 'eventos-traductor.txt'
$tmp = [IO.Path]::GetTempPath()
$nucleos = [Environment]::ProcessorCount
$inicioMonitor = Get-Date
$yo = Get-Process -Id $PID

function Estado([string]$t) { Set-Content -LiteralPath $estadoTxt -Value ('{0:yyyy-MM-dd HH:mm:ss}  {1}' -f (Get-Date), $t) -Encoding UTF8 }
function Evento([string]$t) { Add-Content -LiteralPath $eventosTxt -Value ('{0:yyyy-MM-dd HH:mm:ss}  {1}' -f (Get-Date), $t) -Encoding UTF8 }

# Lectura incremental del registro del proxy (compartido con el juego, que sigue escribiendo).
$script:logPos = 0; $script:logResto = ''
function Leer-Log-Nuevo([string]$ruta) {
    $r = [pscustomobject]@{ lineas = 0; rechazos = 0; graves = 0 }
    if (-not (Test-Path -LiteralPath $ruta)) { return $r }
    $fs = [IO.File]::Open($ruta, 'Open', 'Read', 'ReadWrite')
    try {
        if ($fs.Length -lt $script:logPos) { $script:logPos = 0 }
        $fs.Seek($script:logPos, 'Begin') | Out-Null
        $sr = New-Object IO.StreamReader($fs)
        $texto = $script:logResto + $sr.ReadToEnd()
        $script:logPos = $fs.Position
    } finally { $fs.Dispose() }
    $partes = $texto -split "`n"
    $script:logResto = $partes[-1]
    foreach ($l in $partes[0..($partes.Count - 2)]) {
        if (-not $l) { continue }
        $r.lineas++
        if ($l -match 'rejected') { $r.rechazos++; Evento "RECHAZO: $($l.Trim())" }
        elseif ($l -match 'DeviceRemoved|device removed|DEVICE_REMOVED|hung|poison|failed|FAILED') { $r.graves++; Evento "AVISO: $($l.Trim())" }
    }
    return $r
}

function Temperaturas {
    $h = [ordered]@{}
    foreach ($z in @(Get-CimInstance Win32_PerfFormattedData_Counters_ThermalZoneInformation -ErrorAction SilentlyContinue)) {
        $n = ($z.Name -replace '.*\.', '').ToLower()
        if ($z.HighPrecisionTemperature -gt 0) { $h["temp_${n}_c"] = [math]::Round($z.HighPrecisionTemperature / 10 - 273.15, 1) }
        $h["limite_pasivo_${n}_pct"] = $z.PercentPassiveLimit
        if ($z.ThrottleReasons) { $h["throttle_${n}"] = $z.ThrottleReasons }
    }
    $h
}

$columnas = $null
$segmento = 0
$totales = @{ muestras = 0; rechazos = 0; graves = 0; lineasLog = 0 }
$pids = @()
Estado "Esperando que se abra $Proceso (hasta $EsperaInicialMin min)."
$espera = $EsperaInicialMin

while ((Get-Date) -lt $inicioMonitor.AddHours($MaximoHoras)) {
    $limite = (Get-Date).AddMinutes($espera)
    $p = $null
    while (-not $p -and (Get-Date) -lt $limite) {
        # Ignora procesos ya medidos (un proceso que se está cerrando sigue apareciendo unos segundos).
        $p = Get-Process -Name $Proceso -ErrorAction SilentlyContinue | Where-Object { $pids -notcontains $_.Id } | Select-Object -First 1
        if (-not $p) { Start-Sleep -Seconds 3 }
    }
    if (-not $p) { break }
    $segmento++; $pids += $p.Id
    $log = Join-Path $tmp "fz6-vega-$($p.Id).log"
    $script:logPos = 0; $script:logResto = ''
    $inicioSeg = Get-Date
    $filtro = "Name LIKE 'pid_$($p.Id)_%'"
    $cpuPrev = $p.TotalProcessorTime.TotalMilliseconds; $yoPrev = $yo.TotalProcessorTime.TotalMilliseconds; $relojPrev = Get-Date
    Evento "Segmento ${segmento}: $Proceso PID $($p.Id) detectado; registro del proxy $log"
    Estado "Midiendo segmento $segmento (PID $($p.Id))."

    while ($true) {
        Start-Sleep -Milliseconds ([int]($Intervalo * 1000))
        try { $p.Refresh(); $yo.Refresh() } catch { }
        if ($p.HasExited) { Evento "Segmento ${segmento}: el juego se cerró (código $(try { $p.ExitCode } catch { '?' }))."; break }
        $ahora = Get-Date
        $ms = ($ahora - $relojPrev).TotalMilliseconds
        $cpu = $p.TotalProcessorTime.TotalMilliseconds; $yoCpu = $yo.TotalProcessorTime.TotalMilliseconds
        $fila = [ordered]@{
            hora = $ahora.ToString('HH:mm:ss'); segmento = $segmento; segundos = [int]($ahora - $inicioSeg).TotalSeconds
            cpu_juego_pct = [math]::Round(100 * ($cpu - $cpuPrev) / ($ms * $nucleos), 1)
            cpu_monitor_pct = [math]::Round(100 * ($yoCpu - $yoPrev) / ($ms * $nucleos), 2)
        }
        $cpuPrev = $cpu; $yoPrev = $yoCpu; $relojPrev = $ahora
        try {
            $pi = Get-CimInstance Win32_PerfFormattedData_Counters_ProcessorInformation -Filter "Name='_Total'"
            $fila.cpu_sistema_pct = $pi.PercentProcessorUtility
            $fila.cpu_rendimiento_pct = $pi.PercentProcessorPerformance
            $fila.cpu_mhz_efectivos = [int]($pi.ProcessorFrequency * $pi.PercentProcessorPerformance / 100)
            $hilos = @(Get-CimInstance Win32_PerfFormattedData_Counters_ProcessorInformation -Filter "NOT Name LIKE '%_Total'")
            $fila.cpu_nucleo_max_pct = ($hilos | Measure-Object PercentProcessorUtility -Maximum).Maximum
        } catch { }
        $fila.ram_juego_mb = [int]($p.WorkingSet64 / 1MB)
        $fila.privada_juego_mb = [int]($p.PrivateMemorySize64 / 1MB)
        $fila.hilos_juego = $p.Threads.Count
        try {
            $so = Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory
            $fila.ram_libre_mb = [int]($so.AvailableMBytes)
            $fila.comprometida_mb = [int]($so.CommittedBytes / 1MB)
            $fila.limite_comprometida_mb = [int]($so.CommitLimit / 1MB)
            $fila.paginas_leidas_s = $so.PagesInputPersec
        } catch { }
        try {
            $motores = @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -ErrorAction Stop)
            $propios = $motores | Where-Object { $_.Name -like "pid_$($p.Id)_*" }
            $fila.gpu_3d_juego_pct = [math]::Min(100, [int](($propios | Where-Object { $_.Name -like '*engtype_3D' } | Measure-Object UtilizationPercentage -Sum).Sum))
            $fila.gpu_computo_juego_pct = [math]::Min(100, [int](($propios | Where-Object { $_.Name -like '*engtype_Compute*' } | Measure-Object UtilizationPercentage -Sum).Sum))
            $fila.gpu_copia_juego_pct = [math]::Min(100, [int](($propios | Where-Object { $_.Name -like '*engtype_Copy' } | Measure-Object UtilizationPercentage -Sum).Sum))
            $fila.gpu_3d_total_pct = [math]::Min(100, [int](($motores | Where-Object { $_.Name -like '*engtype_3D' } | Measure-Object UtilizationPercentage -Sum).Sum))
        } catch { }
        try {
            $mem = @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter $filtro)
            $fila.vram_dedicada_juego_mb = [int](($mem | Measure-Object DedicatedUsage -Sum).Sum / 1MB)
            $fila.compartida_juego_mb = [int](($mem | Measure-Object SharedUsage -Sum).Sum / 1MB)
            $ad = @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUAdapterMemory)
            $fila.vram_dedicada_total_mb = [int](($ad | Measure-Object DedicatedUsage -Sum).Sum / 1MB)
            $fila.compartida_total_mb = [int](($ad | Measure-Object SharedUsage -Sum).Sum / 1MB)
        } catch { }
        foreach ($kv in (Temperaturas).GetEnumerator()) { $fila[$kv.Key] = $kv.Value }
        try { $b = Get-CimInstance Win32_Battery | Select-Object -First 1; if ($b) { $fila.bateria_pct = $b.EstimatedChargeRemaining; $fila.enchufada = ($b.BatteryStatus -ne 1) } } catch { }
        $fila.responde = $p.Responding
        if (-not $p.Responding) { Evento "Segmento ${segmento}: el juego no responde (s=$($fila.segundos))." }
        try { $nl = Leer-Log-Nuevo $log; $fila.log_lineas_nuevas = $nl.lineas; $fila.rechazos_nuevos = $nl.rechazos; $fila.avisos_nuevos = $nl.graves
              $totales.rechazos += $nl.rechazos; $totales.graves += $nl.graves; $totales.lineasLog += $nl.lineas } catch { }
        $obj = [pscustomobject]$fila
        if (-not $columnas) { $columnas = @($fila.Keys) }
        $obj | Select-Object $columnas | Export-Csv -LiteralPath $csv -Append -NoTypeInformation -Encoding UTF8 -Force
        $totales.muestras++
        Estado ("Segmento {0} PID {1}: {2} s, CPU {3}%, GPU3D {4}%, RAM juego {5} MB, compartida {6} MB, CPUZ {7} °C, rechazos {8}" -f $segmento, $p.Id, $fila.segundos, $fila.cpu_juego_pct, $fila.gpu_3d_juego_pct, $fila.ram_juego_mb, $fila.compartida_juego_mb, $fila['temp_cpuz_c'], $totales.rechazos)
    }
    try { $nl = Leer-Log-Nuevo $log; $totales.rechazos += $nl.rechazos; $totales.graves += $nl.graves; $totales.lineasLog += $nl.lineas } catch { }
    if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination (Join-Path $Salida "proxy-$($p.Id).log") -Force }
    $espera = $EsperaReinicioMin
    Estado "El juego se cerró; espero $EsperaReinicioMin min por si se vuelve a abrir."
}

# Estabilidad desde los eventos de Windows durante todo el monitoreo.
$ev = @()
$ev += @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000, 1001, 1002; StartTime = $inicioMonitor } -ErrorAction SilentlyContinue | Where-Object { $_.Message -match 'forza|ForteBase' })
$ev += @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; Id = 4101, 41, 6008; StartTime = $inicioMonitor } -ErrorAction SilentlyContinue)
$ev += @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'amdkmdag', 'amdwddmg', 'Display'; StartTime = $inicioMonitor } -ErrorAction SilentlyContinue)
$ev | Sort-Object TimeCreated | ForEach-Object { '{0:yyyy-MM-dd HH:mm:ss}  {1}  {2}  {3}' -f $_.TimeCreated, $_.LogName, $_.Id, ($_.Message -replace '\s+', ' ') } |
    Set-Content -LiteralPath (Join-Path $Salida 'eventos-windows.txt') -Encoding UTF8
Set-Content -LiteralPath (Join-Path $Salida 'fin.txt') -Encoding UTF8 -Value @(
    "Monitoreo: $('{0:yyyy-MM-dd HH:mm:ss}' -f $inicioMonitor) a $('{0:yyyy-MM-dd HH:mm:ss}' -f (Get-Date))",
    "Segmentos (inicios del juego): $segmento; PID: $($pids -join ', ')",
    "Muestras: $($totales.muestras) cada $Intervalo s",
    "Líneas nuevas del registro del proxy: $($totales.lineasLog); rechazos: $($totales.rechazos); avisos: $($totales.graves)",
    "Eventos de Windows relevantes: $($ev.Count) (ver eventos-windows.txt)")
Estado "Monitoreo terminado."
