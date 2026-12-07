# Sesión de medición de rendimiento. No toca el juego, el traductor ni la seguridad; solo lee la configuración de energía.
# Uso: .\sesion-medicion.ps1 -PresentMon <ruta a PresentMon-x64.exe> [-Continuo] [-Etiqueta <nombre>] [-Salida <carpeta>]
#  - Verifica cargador, Smart App Control y que la DLL instalada sea la 7n.
#  - Guarda la configuración del juego al inicio y cada vez que cambia (respaldo de cada configuración).
#  - Registra sensores de la GPU por ADL (reloj, actividad, potencia, temperaturas) cada 250 ms.
#  - Abre PresentMon con permisos de administrador (Windows muestra el aviso de UAC: lo acepta el usuario).
#    Cada grabación se inicia y se detiene con Alt+Shift+F11 dentro del juego.
#  - Al cerrar Forza, resume todo (resumir-presentmon.ps1).
#  -Continuo: PresentMon graba todo sin tecla rápida (la tecla sintética no llega a un proceso elevado, UIPI);
#    las corridas se recortan con marcas.csv (etiqueta,inicio,fin). Abrir la sesión ANTES del juego para que
#    el aviso de UAC aparezca en el escritorio y no detrás de la pantalla completa.
param([string]$Etiqueta = 'sesion', [switch]$Continuo, [string]$Salida = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Fz6Vega\rendimiento'),
      [Parameter(Mandatory)][string]$PresentMon)  # ruta a PresentMon-x.y.z-x64.exe; no se incluye: https://github.com/GameTechDev/PresentMon/releases
$ErrorActionPreference = 'Stop'
$hash7n = '3083704A'
$juego = 'C:\XboxGames\Forza Horizon 6\Content\d3d12.dll'
$config = Join-Path $env:LOCALAPPDATA 'Packages\Microsoft.ForteBaseGame_8wekyb3d8bbwe\LocalCache\Local\LocalStorage_Shared\ForzaUserConfigSelections\UserConfigSelections'
$carpeta = Join-Path $Salida ((Get-Date -Format 'yyyyMMdd-HHmmss') + '_' + ($Etiqueta -replace '[^\w-]', '_'))
New-Item -ItemType Directory -Path $carpeta -Force | Out-Null
$eventos = Join-Path $carpeta 'eventos.txt'
function Anotar($t) { $l = "$(Get-Date -Format 'HH:mm:ss') $t"; $l; Add-Content -LiteralPath $eventos -Value $l -Encoding UTF8 }

Add-Type -AssemblyName System.Windows.Forms
$ac = [System.Windows.Forms.SystemInformation]::PowerStatus.PowerLineStatus
Anotar "Alimentación: $ac $(if ($ac -ne 'Online') { '<- ¡CONECTÁ EL CARGADOR antes de medir!' })"
Anotar "Smart App Control: $((Get-MpComputerStatus).SmartAppControlState)"
$h = if (Test-Path $juego) { (Get-FileHash $juego).Hash } else { 'sin DLL' }
Anotar "DLL instalada: $($h.Substring(0, [Math]::Min(8, $h.Length))) $(if ($h.StartsWith($hash7n)) { '(7n)' } else { '<- NO es la 7n' })"
Anotar "Modo de energía (overlay CA): $((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Power\User\PowerSchemes' -Name ActiveOverlayAcPowerScheme -ErrorAction SilentlyContinue).ActiveOverlayAcPowerScheme)"
$pt = (powercfg /query SCHEME_CURRENT SUB_PROCESSOR PROCTHROTTLEMAX | Select-String '(corriente alterna|AC Power Setting Index).*?(0x[0-9a-f]+)').Matches[0].Groups[2].Value
Anotar "Estado máximo del procesador (CA): $([Convert]::ToInt32($pt, 16)) %"
if (Test-Path $config) { Copy-Item $config (Join-Path $carpeta 'config-inicial.xml'); Anotar 'Configuración del juego respaldada: config-inicial.xml' }

$adl = Join-Path $PSScriptRoot 'AdlSensores.cs'
$jSensores = Start-Job -ArgumentList $adl, (Join-Path $carpeta 'sensores.csv') -ScriptBlock {
    param($cs, $csv)
    Add-Type -Path $cs; [void][AdlSensores]::Iniciar()
    'fecha,gfx_mhz,act_gfx_pct,asic_w,gfx_w,temp_gfx_c,temp_cpu_c,cpu_mhz,mem_mhz,soc_mhz,soc_w,throttler' | Set-Content $csv
    while ($true) {
        $v = [AdlSensores]::Leer(); $s = @{}; for ($i = 0; $i -lt $v.Count; $i += 2) { $s[$v[$i]] = $v[$i + 1] }
        "$((Get-Date).ToString('o')),$($s[1]),$($s[19]),$($s[23]),$($s[30]),$($s[28]),$($s[32]),$($s[34]),$($s[2]),$($s[3]),$($s[17]),$($s[35])" | Add-Content $csv
        Start-Sleep -Milliseconds 250
    }
}
$jConfig = Start-Job -ArgumentList $config, $carpeta -ScriptBlock {
    param($cfg, $dir)
    $ultimo = if (Test-Path $cfg) { (Get-FileHash $cfg).Hash } else { '' }
    while ($true) {
        Start-Sleep -Seconds 2
        if (-not (Test-Path $cfg)) { continue }
        $h = (Get-FileHash $cfg).Hash
        if ($h -ne $ultimo) { $n = "config-$(Get-Date -Format 'HHmmss').xml"; Copy-Item $cfg (Join-Path $dir $n); Add-Content (Join-Path $dir 'eventos.txt') "$(Get-Date -Format 'HH:mm:ss') Configuración cambiada: $n"; $ultimo = $h }
    }
}
# Capturas de Xbox Game Bar (Win+Alt+ImprPant): se copian a la sesión para registrar la calidad visual de cada configuración.
$capturas = Join-Path ([Environment]::GetFolderPath('MyVideos')) 'Captures'
$jCapturas = Start-Job -ArgumentList $capturas, $carpeta -ScriptBlock {
    param($src, $dir)
    $vistos = @{}; if (Test-Path $src) { Get-ChildItem $src -File | ForEach-Object { $vistos[$_.FullName] = 1 } }
    while ($true) {
        Start-Sleep -Seconds 2
        if (-not (Test-Path $src)) { continue }
        foreach ($c in Get-ChildItem $src -File | Where-Object { -not $vistos.ContainsKey($_.FullName) }) {
            Start-Sleep -Seconds 1; $vistos[$c.FullName] = 1
            $n = "captura-$(Get-Date -Format 'HHmmss')-$($c.Name)"; Copy-Item $c.FullName (Join-Path $dir $n)
            Add-Content (Join-Path $dir 'eventos.txt') "$(Get-Date -Format 'HH:mm:ss') Captura guardada: $n"
        }
    }
}

$csv = Join-Path $carpeta $(if ($Continuo) { 'presentmon-continuo.csv' } else { 'presentmon.csv' })
$argumentos = @('--process_name', 'forzahorizon6.exe', '--output_file', "`"$csv`"", '--v2_metrics', '--date_time', '--terminate_on_proc_exit')
$argumentos += if ($Continuo) { @('--session_name', 'Fz6VegaContinuo', '--stop_existing_session') }
               else { @('--hotkey', 'alt+shift+f11', '--session_name', 'Fz6VegaMedicion', '--stop_existing_session') }
if ($Continuo) { 'etiqueta,inicio,fin' | Set-Content (Join-Path $carpeta 'marcas.csv') }
Anotar 'Abriendo PresentMon como administrador (aceptá el aviso de Windows)...'
try {
    $pm = Start-Process -FilePath $PresentMon -ArgumentList $argumentos -Verb RunAs -PassThru
    Anotar $(if ($Continuo) { "PresentMon en marcha (continuo). Abrí Forza y anotá cada corrida en marcas.csv. Cerrá PresentMon con Ctrl+C al terminar." } else { "PresentMon en marcha. Abrí Forza; en cada prueba: Alt+Shift+F11 al empezar y Alt+Shift+F11 al terminar." })
    $pm.WaitForExit()
    Anotar 'PresentMon terminó (Forza cerrado).'
} catch { Anotar "PresentMon no se inició: $($_.Exception.Message)" }
finally {
    Stop-Job $jSensores, $jConfig, $jCapturas; Remove-Job $jSensores, $jConfig, $jCapturas -Force
}
& (Join-Path $PSScriptRoot 'resumir-presentmon.ps1') -Carpeta $carpeta
Anotar "Evidencia en $carpeta"
