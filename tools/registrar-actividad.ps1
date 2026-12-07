# Registro pasivo (sin permisos de administrador) de la actividad de otros procesos durante el benchmark:
# uso de los motores de la GPU por proceso (contadores "GPU Engine") y CPU por proceso, cada ~2 s.
# Sirve para detectar procesos que compiten con el juego por la GPU integrada o por el presupuesto de energía.
# Salida: <carpeta>\actividad.csv (fecha,proceso,pid,gpu_pct,cpu_pct). Termina al crearse <carpeta>\detener-actividad.txt.
# Uso: .\registrar-actividad.ps1 -Carpeta <carpeta de la sesión>
param([Parameter(Mandatory)][string]$Carpeta, [double]$UmbralPct = 1.0)
$ErrorActionPreference = 'Stop'
$csv = Join-Path $Carpeta 'actividad.csv'; $stop = Join-Path $Carpeta 'detener-actividad.txt'
$w = New-Object IO.StreamWriter ([IO.FileStream]::new($csv, 'Append', 'Write', 'ReadWrite')); $w.AutoFlush = $true
if ($w.BaseStream.Length -eq 0) { $w.WriteLine('fecha,proceso,pid,gpu_pct,cpu_pct') }
$inv = [Globalization.CultureInfo]::InvariantCulture; $nucleos = [Environment]::ProcessorCount
while (-not (Test-Path $stop)) {
    $f = (Get-Date).ToString('o')
    $gpu = @{}
    try {
        foreach ($m in (Get-Counter '\GPU Engine(*)\Utilization Percentage' -ErrorAction Stop).CounterSamples) {
            if ($m.InstanceName -match 'pid_(\d+)_') { $p = [int]$Matches[1]; $gpu[$p] = [double]$gpu[$p] + $m.CookedValue }
        }
    } catch { }
    $muestra = @{}
    try {
        $c = (Get-Counter '\Process(*)\% Processor Time' -ErrorAction Stop).CounterSamples
        foreach ($m in $c) { if ($m.InstanceName -notin '_total', 'idle') { $muestra[$m.InstanceName] = [double]$muestra[$m.InstanceName] + $m.CookedValue / $nucleos } }
    } catch { }
    $nombres = @{}; Get-Process | ForEach-Object { $nombres[$_.Id] = $_.ProcessName }
    foreach ($p in $gpu.Keys) {
        $n = $nombres[$p]; $cp = if ($n) { [double]$muestra[$n.ToLower()] } else { 0 }
        if ($gpu[$p] -ge $UmbralPct) { $w.WriteLine([string]::Format($inv, '{0},{1},{2},{3:F1},{4:F1}', $f, $n, $p, $gpu[$p], $cp)) }
    }
    foreach ($n in $muestra.Keys) { if ($muestra[$n] -ge 5) { $w.WriteLine([string]::Format($inv, '{0},{1},,,{2:F1}', $f, $n, $muestra[$n])) } }
    Start-Sleep -Seconds 1
}
$w.Close(); Remove-Item $stop
