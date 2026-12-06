# Registra uso de CPU, RAM, GPU y memoria de video de Forza Horizon 6 y comprueba la estabilidad.
# Uso: MedirRendimiento.cmd [-Minutos 10] [-Intervalo 2] [-Etiqueta "ruta costera"]
# Ejecutalo y después iniciá Forza (o con Forza ya abierto). Termina al pasar -Minutos o al cerrarse
# el juego. Los FPS no se miden aquí (ver PROCEDIMIENTO-MEDICION.md: Xbox Game Bar).
# Salida: Documentos\Fz6Vega\mediciones\medicion-<fecha>.csv y un resumen .txt al lado.
param([double]$Minutos = 10, [double]$Intervalo = 2, [string]$Etiqueta = '', [string]$Proceso = 'forzahorizon6')
$ErrorActionPreference = 'Stop'

$carpeta = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Fz6Vega\mediciones'
New-Item -ItemType Directory -Path $carpeta -Force | Out-Null
$nombre = 'medicion-{0:yyyyMMdd-HHmmss}' -f (Get-Date)
$csv = Join-Path $carpeta "$nombre.csv"
$resumen = Join-Path $carpeta "$nombre.txt"

Write-Host "Esperando el proceso $Proceso (hasta 5 minutos)..." -ForegroundColor Cyan
$limiteEspera = (Get-Date).AddMinutes(5)
do { $p = Get-Process -Name $Proceso -ErrorAction SilentlyContinue | Select-Object -First 1; if (-not $p) { Start-Sleep -Seconds 2 } }
while (-not $p -and (Get-Date) -lt $limiteEspera)
if (-not $p) { throw "No se encontró el proceso $Proceso." }

$inicio = Get-Date
$nucleos = [Environment]::ProcessorCount
$filtro = "Name LIKE 'pid_$($p.Id)_%'"
$cpuPrevio = $p.TotalProcessorTime.TotalMilliseconds
$relojPrevio = Get-Date
$muestras = New-Object System.Collections.Generic.List[object]
Write-Host ("Midiendo PID {0} cada {1} s durante {2} min. Salida: {3}" -f $p.Id, $Intervalo, $Minutos, $csv) -ForegroundColor Cyan

while ((Get-Date) -lt $inicio.AddMinutes($Minutos)) {
    Start-Sleep -Milliseconds ([int]($Intervalo * 1000))
    $p.Refresh()
    if ($p.HasExited) { Write-Host 'El juego se cerró.' -ForegroundColor Yellow; break }
    $ahora = Get-Date
    $cpu = $p.TotalProcessorTime.TotalMilliseconds
    $cpuPct = [math]::Round(100 * ($cpu - $cpuPrevio) / (($ahora - $relojPrevio).TotalMilliseconds * $nucleos), 1)
    $cpuPrevio = $cpu; $relojPrevio = $ahora
    $motores = @(Get-CimInstance -ClassName Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -Filter $filtro -ErrorAction SilentlyContinue)
    $gpu3d = ($motores | Where-Object { $_.Name -like '*engtype_3D' } | Measure-Object UtilizationPercentage -Sum).Sum
    $gpuCopia = ($motores | Where-Object { $_.Name -like '*engtype_Copy' } | Measure-Object UtilizationPercentage -Sum).Sum
    $gpuComputo = ($motores | Where-Object { $_.Name -like '*engtype_Compute*' } | Measure-Object UtilizationPercentage -Sum).Sum
    $mem = @(Get-CimInstance -ClassName Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter $filtro -ErrorAction SilentlyContinue)
    $so = Get-CimInstance -ClassName Win32_OperatingSystem
    $m = [pscustomobject]@{
        segundos          = [int]($ahora - $inicio).TotalSeconds
        cpu_pct           = $cpuPct
        ram_mb            = [int]($p.WorkingSet64 / 1MB)
        privada_mb        = [int]($p.PrivateMemorySize64 / 1MB)
        gpu_3d_pct        = [math]::Min(100, [int]$gpu3d)
        gpu_copia_pct     = [math]::Min(100, [int]$gpuCopia)
        gpu_computo_pct   = [math]::Min(100, [int]$gpuComputo)
        vram_dedicada_mb  = [int](($mem | Measure-Object DedicatedUsage -Sum).Sum / 1MB)
        vram_compartida_mb= [int](($mem | Measure-Object SharedUsage -Sum).Sum / 1MB)
        ram_libre_sistema_mb = [int]($so.FreePhysicalMemory / 1KB)
        responde          = $p.Responding
    }
    $muestras.Add($m)
    $m | Export-Csv -LiteralPath $csv -Append -NoTypeInformation -Encoding UTF8
    Write-Host ("{0,5}s  CPU {1,5}%  RAM {2,6} MB  GPU 3D {3,3}%  VRAM ded {4,5} MB comp {5,5} MB  {6}" -f $m.segundos, $m.cpu_pct, $m.ram_mb, $m.gpu_3d_pct, $m.vram_dedicada_mb, $m.vram_compartida_mb, $(if ($m.responde) { '' } else { 'NO RESPONDE' }))
}

# Estabilidad: cierres inesperados, reinicios del controlador (TDR) y rechazos del proxy.
$fin = Get-Date
$cierres = @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000, 1002; StartTime = $inicio } -ErrorAction SilentlyContinue | Where-Object { $_.Message -match 'forzahorizon6' })
$tdr = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; Id = 4101; StartTime = $inicio } -ErrorAction SilentlyContinue)
$log = Join-Path ([IO.Path]::GetTempPath()) "fz6-vega-$($p.Id).log"
$rechazos = if (Test-Path -LiteralPath $log) { @(Select-String -LiteralPath $log -Pattern 'rejected' -SimpleMatch).Count } else { 'sin registro' }

function Est($campo) {
    $v = $muestras | Measure-Object $campo -Average -Maximum -Minimum
    if (-not $v.Count) { return 'sin datos' }
    '{0:N1} promedio, {1} mínimo, {2} máximo' -f $v.Average, $v.Minimum, $v.Maximum
}
$noResponde = @($muestras | Where-Object { -not $_.responde }).Count
$texto = @"
Medición Fz6 Vega $('{0:yyyy-MM-dd HH:mm}' -f $inicio) - $('{0:HH:mm}' -f $fin)  $Etiqueta
Proceso: $Proceso PID $($p.Id), muestras: $($muestras.Count) cada $Intervalo s
CPU del juego (% del total):  $(Est 'cpu_pct')
RAM (working set, MB):        $(Est 'ram_mb')
GPU motor 3D (%):             $(Est 'gpu_3d_pct')
GPU motor de copia (%):       $(Est 'gpu_copia_pct')
VRAM dedicada (MB):           $(Est 'vram_dedicada_mb')
VRAM compartida (MB):         $(Est 'vram_compartida_mb')
RAM libre del sistema (MB):   $(Est 'ram_libre_sistema_mb')
Muestras sin respuesta:       $noResponde
Juego cerrado durante la medición: $($p.HasExited)
Cierres inesperados (Application 1000/1002): $($cierres.Count)
Reinicios del controlador de video (System 4101, TDR): $($tdr.Count)
Rechazos de barreras en el registro del proxy: $rechazos
FPS: anotar a mano desde Xbox Game Bar (ver PROCEDIMIENTO-MEDICION.md).
"@
Set-Content -LiteralPath $resumen -Value $texto -Encoding UTF8
Write-Host ''; Write-Host $texto -ForegroundColor Green
Write-Host "CSV: $csv"
