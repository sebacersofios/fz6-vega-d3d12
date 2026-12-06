# Instala el parche Fz6 Vega: copia d3d12.dll en la carpeta Content de Forza Horizon 6.
# Uso: Instalar.cmd [-Revision 7n|7o] [-Diagnostico] [-Forzar]
#   -Revision     revisión a instalar (por defecto, la indicada en paquete.json)
#   -Diagnostico  registro detallado (más lento; para investigar fallos)
#   -Forzar       no pedir confirmación si la versión del juego no está validada (no recomendado)
param(
    [string]$Revision = '',
    [switch]$Diagnostico,
    [switch]$Forzar
)
. (Join-Path $PSScriptRoot 'Comun.ps1')

if (-not $Revision) { $Revision = $Config.revisionPredeterminada }
$info = $Config.revisiones.$Revision
if (-not $info) { Fallar "Revisión desconocida: $Revision. Disponibles: $(($Config.revisiones.PSObject.Properties.Name) -join ', ')." }

Escribir "== Parche Fz6 Vega: instalación (revisión $Revision) ==" Cyan
Escribir "   $($info.descripcion)"
if ($info.estado -ne 'validada') { Escribir "   AVISO: estado de la revisión: $($info.estado)." Yellow }

if (Forza-Abierto) { Fallar 'Forza Horizon 6 está abierto. Cerralo y volvé a ejecutar el instalador.' }
$juego = Buscar-Juego
$destino = Join-Path $juego 'd3d12.dll'
$origen = Join-Path $Paquete ("dll\{0}\d3d12.dll" -f $Revision)

# 1. Integridad del paquete.
if (-not (Test-Path -LiteralPath $origen)) { Fallar "Falta $origen en el paquete." }
$hashOrigen = (Get-FileHash -LiteralPath $origen -Algorithm SHA256).Hash
if ($hashOrigen -ine $info.sha256) { Fallar "La DLL del paquete no coincide con su SHA-256 registrado ($hashOrigen). El paquete está dañado o fue modificado." }
Escribir "   DLL del paquete verificada: $hashOrigen" Green

# 2. Versión del juego.
$huella = Leer-Huella $juego
$diferencias = Comparar-Huella $huella
if ($diferencias.Count) {
    Escribir '' ; Escribir '   ATENCIÓN: esta versión de Forza Horizon 6 NO está validada con el parche.' Yellow
    $diferencias | ForEach-Object { Escribir "   - $_" Yellow }
    Escribir '   Una actualización del juego puede cambiar su uso de Direct3D 12. Puede fallar al iniciar o mostrar un error (FHE01/FHC00).' Yellow
    if (-not $Forzar -and -not (Confirmar '   ¿Instalar de todos modos?')) { Anotar "Instalación cancelada: versión no validada ($($diferencias -join '; '))"; Escribir 'Instalación cancelada. No se modificó nada.'; return }
    Anotar "Instalación sobre versión no validada: $($diferencias -join '; ')"
} else {
    Escribir "   Versión del juego validada: $($huella.versionManifiesto)" Green
}

# 3. Archivo existente en la carpeta del juego: solo se reemplaza si es del parche.
if (Test-Path -LiteralPath $destino) {
    $previa = Revision-De $destino
    if (-not $previa) { Fallar "Ya existe $destino y no es una DLL de este parche. No la toco: revisala a mano." }
    Escribir "   Reemplazo la revisión instalada ($previa)."
}

# 4. Prueba de carga (Smart App Control). No modifica ninguna configuración.
$carga = Probar-Carga $origen
Escribir "   Prueba de carga: $(Texto-Carga $carga)" $(if ($carga) { 'Red' } else { 'Green' })
if ($carga) {
    $alternativa = $Config.revisiones.PSObject.Properties | Where-Object { $_.Name -ne $Revision -and $_.Value.estado -eq 'validada' } | Select-Object -First 1
    $texto = "Windows no permite cargar la DLL de la revisión $Revision; Forza fallaría al iniciar."
    if ($alternativa) { $texto += " Podés instalar la revisión $($alternativa.Name): Instalar.cmd -Revision $($alternativa.Name)." }
    Fallar $texto
}

# 5. Copia y verificación.
Copy-Item -LiteralPath $origen -Destination $destino -Force
if ((Get-FileHash -LiteralPath $destino -Algorithm SHA256).Hash -ine $info.sha256) { Remove-Item -LiteralPath $destino -Force; Fallar 'La copia instalada no coincide con el paquete; la quité.' }

# 6. Nivel de registro.
$bandera = Join-Path $juego $Bandera
if ($Diagnostico) {
    if ($info.diagnosticoSeleccionable) { Set-Content -LiteralPath $bandera -Value 'Registro detallado del parche Fz6 Vega. Borrar este archivo (o Diagnostico.cmd -Desactivar) para volver al modo normal.' -Encoding UTF8 }
    else { Escribir "   La revisión $Revision siempre registra en modo detallado." Yellow }
} elseif (Test-Path -LiteralPath $bandera) { Remove-Item -LiteralPath $bandera -Force }

# 7. Estado.
New-Item -ItemType Directory -Path $Estado -Force | Out-Null
[pscustomobject]@{
    revision = $Revision; sha256 = $info.sha256; destino = $destino; fecha = (Get-Date).ToString('o')
    diagnostico = [bool]$Diagnostico; huellaJuego = $huella; versionValidada = ($diferencias.Count -eq 0)
} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $EstadoJson -Encoding UTF8
Anotar "Instalada revisión $Revision ($($info.sha256)) en $destino; juego $($huella.versionManifiesto); diagnóstico=$([bool]$Diagnostico)"

Escribir ''; Escribir "Listo. Parche instalado (revisión $Revision)." Green
Escribir 'Iniciá Forza Horizon 6 normalmente desde la app Xbox o el menú Inicio.'
Escribir 'Antes de jugar después de una actualización del juego, ejecutá Comprobar.cmd.'
