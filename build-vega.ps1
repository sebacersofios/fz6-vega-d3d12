param(
    [string]$Compiler = 'C:\msys64\ucrt64\bin\g++.exe'
)

$ErrorActionPreference = 'Stop'
$compilerPath = (Resolve-Path -LiteralPath $Compiler).Path
$oldPath = $env:Path
Push-Location -LiteralPath $PSScriptRoot
try {
    $env:Path = ('{0};{1}' -f (Split-Path -Parent $compilerPath), $oldPath)
    $common = @('-std=c++20','-O2','-Wall','-Wextra','-Wno-cast-function-type','-Werror')
    & $compilerPath @common -fsyntax-only vega/compile_checks.cpp
    if ($LASTEXITCODE -ne 0) { throw 'Fallaron las comprobaciones estáticas.' }
    Write-Output 'PASS compile-time translator and Windows COM ABI checks'
    & $compilerPath @common -fsyntax-only vega/pattern_coverage.cpp
    if ($LASTEXITCODE -ne 0) { throw 'Un patrón de barreras registrado en Forza no tiene traducción.' }
    Write-Output 'PASS compile-time coverage of the 259 recorded Forza barrier patterns (attempts 8-19)'
    New-Item -ItemType Directory -Path bld -Force | Out-Null
    & $compilerPath @common -static -shared -o bld/d3d12.dll vega/proxy.cpp vega/forwarders.S vega/d3d12.def -ldxgi -luuid
    if ($LASTEXITCODE -ne 0) { throw 'No se pudo compilar la DLL.' }
    & $compilerPath @common -static -o bld/vega-probe.exe vega/probe.cpp -ldxgi -luuid
    if ($LASTEXITCODE -ne 0) { throw 'No se pudo compilar el banco de pruebas.' }
    & $compilerPath @common -static -shared -DVEGA_PROBE_LIBRARY -o bld/vega-probe.dll vega/probe.cpp -ldxgi -luuid
    if ($LASTEXITCODE -ne 0) { throw 'No se pudo compilar la biblioteca de pruebas.' }
    Get-FileHash -LiteralPath bld/d3d12.dll,bld/vega-probe.exe,bld/vega-probe.dll -Algorithm SHA256 | Format-List
} finally {
    $env:Path = $oldPath
    Pop-Location
}
