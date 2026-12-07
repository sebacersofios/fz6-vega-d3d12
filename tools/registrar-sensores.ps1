# Registro pasivo, sin permisos de administrador: sensores ADL cada 250 ms (sensores.csv) y respaldo de la
# configuración del juego cada vez que cambia (config-HHmmss.xml). Termina al crearse <carpeta>\detener.txt.
# Uso: .\registrar-sensores.ps1 -Carpeta <carpeta de la sesión>
param([Parameter(Mandatory)][string]$Carpeta)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Path $Carpeta -Force | Out-Null
Add-Type -Path (Join-Path $PSScriptRoot 'AdlSensores.cs'); [void][AdlSensores]::Iniciar()
$cfg = Join-Path $env:LOCALAPPDATA 'Packages\Microsoft.ForteBaseGame_8wekyb3d8bbwe\LocalCache\Local\LocalStorage_Shared\ForzaUserConfigSelections\UserConfigSelections'
$csv = Join-Path $Carpeta 'sensores.csv'; $stop = Join-Path $Carpeta 'detener.txt'; $eventos = Join-Path $Carpeta 'eventos.txt'
# Un único manejador abierto (FileShare.ReadWrite): OneDrive bloquea el archivo si se abre y cierra en cada línea.
$nuevo = -not (Test-Path $csv); $w = New-Object IO.StreamWriter ([IO.FileStream]::new($csv, 'Append', 'Write', 'ReadWrite')); $w.AutoFlush = $true
if ($nuevo) { $w.WriteLine('fecha,gfx_mhz,act_gfx_pct,asic_w,gfx_w,temp_gfx_c,temp_cpu_c,cpu_mhz,mem_mhz,soc_mhz,soc_w,throttler') }
$ultimo = ''; $n = 0
while (-not (Test-Path $stop)) {
    $v = [AdlSensores]::Leer(); $s = @{}; for ($i = 0; $i -lt $v.Count; $i += 2) { $s[$v[$i]] = $v[$i + 1] }
    "$((Get-Date).ToString('o')),$($s[1]),$($s[19]),$($s[23]),$($s[30]),$($s[28]),$($s[32]),$($s[34]),$($s[2]),$($s[3]),$($s[17]),$($s[35])" | ForEach-Object { $w.WriteLine($_) }
    if (($n++ % 8) -eq 0 -and (Test-Path $cfg)) {
        $h = (Get-FileHash $cfg).Hash
        if ($h -ne $ultimo) {
            $nom = "config-$(Get-Date -Format 'HHmmss').xml"
            try { Copy-Item $cfg (Join-Path $Carpeta $nom); Add-Content $eventos "$(Get-Date -Format 'HH:mm:ss') Configuración: $nom"; $ultimo = $h } catch { }  # OneDrive: reintenta en la próxima vuelta
        }
    }
    Start-Sleep -Milliseconds 250
}
$w.Close(); Remove-Item $stop; Add-Content $eventos "$(Get-Date -Format 'HH:mm:ss') Registro de sensores detenido"
