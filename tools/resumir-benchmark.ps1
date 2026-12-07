# Compara configuraciones a partir del benchmark integrado de Forza (resultados-benchmark.csv, transcritos de la
# pantalla de resultados) y de los sensores ADL (sensores.csv) recortados por marcas.csv (etiqueta,inicio,fin).
# Las etiquetas tienen la forma <config>-R<n>; se agrupa por <config>. No toca el juego ni el sistema.
# Uso: .\resumir-benchmark.ps1 -Carpeta <carpeta de la sesión>
param([Parameter(Mandatory)][string]$Carpeta)
$ErrorActionPreference = 'Stop'
$inv = [Globalization.CultureInfo]::InvariantCulture
function Num($s) { $x = 0.0; if ([double]::TryParse("$s", [Globalization.NumberStyles]::Float, $inv, [ref]$x)) { $x } else { [double]::NaN } }
function Mediana([double[]]$v) { $o = @($v | Where-Object { -not [double]::IsNaN($_) } | Sort-Object); if (-not $o.Count) { return [double]::NaN }; $o[[int][Math]::Floor(($o.Count - 1) / 2)] }
function Prom([double[]]$v) { $o = @($v | Where-Object { -not [double]::IsNaN($_) }); if (-not $o.Count) { return [double]::NaN }; ($o | Measure-Object -Average).Average }

$bench = @(Import-Csv (Join-Path $Carpeta 'resultados-benchmark.csv'))
$marcas = @{}; Import-Csv (Join-Path $Carpeta 'marcas.csv') | ForEach-Object { $marcas[$_.etiqueta] = @([datetime]::Parse($_.inicio, $inv), [datetime]::Parse($_.fin, $inv)) }
$sens = @(Import-Csv (Join-Path $Carpeta 'sensores.csv') | ForEach-Object {
    [pscustomobject]@{ T = [datetime]::Parse($_.fecha.Substring(0, 23), $inv); Gfx = Num $_.gfx_mhz; Act = Num $_.act_gfx_pct; Asic = Num $_.asic_w
                       GfxW = Num $_.gfx_w; TGpu = Num $_.temp_gfx_c; TCpu = Num $_.temp_cpu_c; Cpu = Num $_.cpu_mhz; Mem = Num $_.mem_mhz } })  # mem_mhz falta en sesiones viejas (NaN)

$filas = foreach ($b in $bench) {
    $m = $marcas[$b.corrida]; $s = if ($m) { @($sens | Where-Object { $_.T -ge $m[0] -and $_.T -le $m[1] }) } else { @() }
    [pscustomobject]@{
        Config = ($b.corrida -replace '-R\d+$', ''); Corrida = $b.corrida; Render = $b.resolucion_render
        FPS = Num $b.gpu_prom; Low1 = Num $b.gpu_1; Low01 = Num $b.gpu_01; Logrado = Num $b.fps_logrado
        SimCpu = Num $b.sim_cpu_prom; ProcCpu = Num $b.proc_cpu_prom; Interm = Num $b.intermitencias; Lat = Num $b.latencia_ms
        Muestras = $s.Count
        GfxMed = Mediana ($s.Gfx); GfxMin = if ($s.Count) { ($s.Gfx | Measure-Object -Minimum).Minimum } else { [double]::NaN }
        Act = Mediana ($s.Act); Asic = Mediana ($s.Asic); GfxW = Mediana ($s.GfxW); Cpu = Mediana ($s.Cpu); Mem = Mediana ($s.Mem)
        TGpuIni = if ($s.Count) { $s[0].TGpu } else { [double]::NaN }; TGpuMax = if ($s.Count) { ($s.TGpu | Measure-Object -Maximum).Maximum } else { [double]::NaN }
        TCpuMax = if ($s.Count) { ($s.TCpu | Measure-Object -Maximum).Maximum } else { [double]::NaN }
    }
}
$filas | Export-Csv (Join-Path $Carpeta 'resumen-benchmark-corridas.csv') -NoTypeInformation -Encoding UTF8

$base = $null
$salida = @('Comparación por configuración (benchmark integrado de 60 s; FPS de GPU = costo de renderizado sin la espera de VSync).',
            'Valores: promedio de las corridas [mín–máx]. Sensores: mediana dentro de la ventana de cada corrida.', '')
$tabla = foreach ($g in ($filas | Group-Object Config)) {
    $r = @($g.Group); $rng = { param($p) $v = @($r | ForEach-Object { $_.$p }); '{0:N1} [{1:N1}–{2:N1}]' -f (Prom $v), ($v | Measure-Object -Minimum).Minimum, ($v | Measure-Object -Maximum).Maximum }
    $fps = Prom ($r.FPS); if (-not $base) { $base = $fps }
    $o = [pscustomobject]@{
        Config = $g.Name; Corridas = $r.Count; Render = $r[0].Render
        FPS_GPU = & $rng 'FPS'; Low1 = & $rng 'Low1'; Low01 = & $rng 'Low01'; VsBase = '{0:+0.0;-0.0} %' -f (100 * ($fps / $base - 1))
        Frametime_ms = '{0:N1}' -f (1000 / $fps); Logrado = & $rng 'Logrado'; SimCPU = '{0:N1}' -f (Prom ($r.SimCpu)); ProcCPU = '{0:N1}' -f (Prom ($r.ProcCpu))
        Intermitencias = ($r.Interm | Measure-Object -Sum).Sum; Latencia_ms = '{0:N1}' -f (Prom ($r.Lat))
        GPU_MHz = '{0:N0} (mín {1:N0})' -f (Prom ($r.GfxMed)), ($r.GfxMin | Measure-Object -Minimum).Minimum
        Actividad = '{0:N0} %' -f (Prom ($r.Act)); APU_W = '{0:N1}' -f (Prom ($r.Asic)); GPU_W = '{0:N1}' -f (Prom ($r.GfxW)); CPU_MHz = '{0:N0}' -f (Prom ($r.Cpu)); Mem_MHz = '{0:N0}' -f (Prom ($r.Mem))
        TempGPU = '{0:N0}→{1:N0} °C' -f ($r[0].TGpuIni), (($r.TGpuMax | Measure-Object -Maximum).Maximum); TempCPUmax = '{0:N0} °C' -f (($r.TCpuMax | Measure-Object -Maximum).Maximum)
        FPSporW = '{0:N2}' -f ($fps / (Prom ($r.Asic)))
    }
    $o
}
$salida += ($tabla | Format-List | Out-String -Width 200)
$salida | Set-Content (Join-Path $Carpeta 'resumen-benchmark.txt') -Encoding UTF8
$tabla | Export-Csv (Join-Path $Carpeta 'resumen-benchmark.csv') -NoTypeInformation -Encoding UTF8
$salida
