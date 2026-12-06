# Funciones compartidas del parche Fz6 Vega (Windows PowerShell 5.1 o posterior).
# No modifica protecciones de Windows ni el antitrampas: solo copia, verifica y quita d3d12.dll
# en la carpeta del juego, y guarda un registro de estado en %LOCALAPPDATA%\Fz6Vega.

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2

$script:Paquete      = Split-Path -Parent $PSScriptRoot
$script:Config       = Get-Content -LiteralPath (Join-Path $Paquete 'paquete.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$script:PaqueteAppx  = 'Microsoft.ForteBaseGame'
$script:Aumid        = 'Microsoft.ForteBaseGame_8wekyb3d8bbwe!Forzahorizon6'
$script:Estado       = Join-Path $env:LOCALAPPDATA 'Fz6Vega'
$script:EstadoJson   = Join-Path $Estado 'instalacion.json'
$script:Bitacora     = Join-Path $Estado 'bitacora.txt'
$script:Bandera      = 'fz6-vega-diagnostico.txt'

function Escribir([string]$texto, [string]$color = 'Gray') { Write-Host $texto -ForegroundColor $color }
function Anotar([string]$texto) {
    New-Item -ItemType Directory -Path $Estado -Force | Out-Null
    Add-Content -LiteralPath $Bitacora -Value ('{0:yyyy-MM-dd HH:mm:ss}  {1}' -f (Get-Date), $texto) -Encoding UTF8
}
function Fallar([string]$texto) { Anotar "ERROR: $texto"; throw $texto }

# Carpeta Content del juego: la de la configuración, o la que informa el paquete instalado.
function Buscar-Juego {
    $candidatas = @($Config.carpetaJuego)
    $appx = Get-AppxPackage -Name $PaqueteAppx -ErrorAction SilentlyContinue | Select-Object -First 1
    foreach ($c in $candidatas) {
        if ($c -and (Test-Path -LiteralPath (Join-Path $c 'appxmanifest.xml'))) { return (Resolve-Path -LiteralPath $c).Path }
    }
    Fallar "No encontré la carpeta del juego. Revisá 'carpetaJuego' en paquete.json (paquete instalado: $(if ($appx) { $appx.Version } else { 'ninguno' }))."
}

# Huella de la versión instalada del juego.
function Leer-Huella([string]$juego) {
    $manifiesto = ([xml](Get-Content -LiteralPath (Join-Path $juego 'appxmanifest.xml') -Raw)).Package.Identity
    if ($manifiesto.Name -ne $PaqueteAppx) { Fallar "La carpeta $juego no es de Forza Horizon 6 ($($manifiesto.Name))." }
    $appx = Get-AppxPackage -Name $PaqueteAppx -ErrorAction SilentlyContinue | Select-Object -First 1
    $exe = Get-Item -LiteralPath (Join-Path $juego 'forzahorizon6.exe')
    $agility = Join-Path $juego 'd3d12\D3D12Core.dll'
    [pscustomobject]@{
        versionManifiesto = [string]$manifiesto.Version
        versionPaquete    = if ($appx) { [string]$appx.Version } else { '' }
        exeBytes          = [int64]$exe.Length
        agilityVersion    = if (Test-Path -LiteralPath $agility) { [string](Get-Item -LiteralPath $agility).VersionInfo.FileVersion } else { '' }
        agilitySha256     = if (Test-Path -LiteralPath $agility) { (Get-FileHash -LiteralPath $agility -Algorithm SHA256).Hash } else { '' }
    }
}

# Diferencias entre la huella actual y la versión validada. Vacío = versión validada.
function Comparar-Huella($huella) {
    $v = $Config.juegoValidado
    $dif = @()
    if ($huella.versionManifiesto -ne $v.version) { $dif += "versión del juego $($huella.versionManifiesto) (validada: $($v.version))" }
    if ($huella.versionPaquete -and $huella.versionPaquete -ne $v.version) { $dif += "versión del paquete de la Store $($huella.versionPaquete) (validada: $($v.version))" }
    if ($huella.exeBytes -ne [int64]$v.exeBytes) { $dif += "tamaño de forzahorizon6.exe $($huella.exeBytes) bytes (validado: $($v.exeBytes))" }
    if ($huella.agilitySha256 -ne $v.agilitySha256) { $dif += "Agility SDK del juego $($huella.agilityVersion) (validado: $($v.agilityVersion))" }
    return ,$dif
}

function Forza-Abierto { [bool](Get-Process -Name forzahorizon6 -ErrorAction SilentlyContinue) }

# Revisión del paquete cuyo hash coincide con un archivo; $null si no es del parche.
function Revision-De([string]$archivo) {
    if (-not (Test-Path -LiteralPath $archivo)) { return $null }
    $hash = (Get-FileHash -LiteralPath $archivo -Algorithm SHA256).Hash
    foreach ($p in $Config.revisiones.PSObject.Properties) { if ($p.Value.sha256 -ieq $hash) { return $p.Name } }
    return $null
}

function Leer-Estado {
    if (Test-Path -LiteralPath $EstadoJson) { return Get-Content -LiteralPath $EstadoJson -Raw -Encoding UTF8 | ConvertFrom-Json }
    return $null
}

# Prueba de carga en un proceso aparte: detecta si el Control de aplicaciones (Smart App Control)
# bloquea la DLL. No cambia ninguna configuración; solo informa.
function Probar-Carga([string]$dll) {
    $codigo = @'
param($ruta)
Add-Type -Namespace Fz6 -Name Nativo -MemberDefinition @"
[DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)] public static extern System.IntPtr LoadLibraryExW(string f, System.IntPtr h, uint flags);
[DllImport("kernel32.dll")] public static extern bool FreeLibrary(System.IntPtr h);
"@
$h = [Fz6.Nativo]::LoadLibraryExW($ruta, [IntPtr]::Zero, 8)
if ($h -eq [IntPtr]::Zero) { [Runtime.InteropServices.Marshal]::GetLastWin32Error() } else { [void][Fz6.Nativo]::FreeLibrary($h); 0 }
'@
    $temporal = Join-Path $env:TEMP ('fz6vega-prueba-{0}.ps1' -f [guid]::NewGuid().ToString('N'))
    Set-Content -LiteralPath $temporal -Value $codigo -Encoding UTF8
    try {
        $salida = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $temporal $dll 2>&1
        return [int]($salida | Select-Object -Last 1)
    } finally { Remove-Item -LiteralPath $temporal -Force -ErrorAction SilentlyContinue }
}

function Texto-Carga([int]$codigo) {
    switch ($codigo) {
        0       { 'se carga correctamente' }
        4551    { 'BLOQUEADA por el Control de aplicaciones / Smart App Control (error 4551)' }
        default { "no se pudo cargar (error de Windows $codigo)" }
    }
}

function Confirmar([string]$pregunta, [string]$respuesta = 'SI') {
    $r = Read-Host "$pregunta Escribí $respuesta para continuar"
    return ($r -ceq $respuesta)
}
