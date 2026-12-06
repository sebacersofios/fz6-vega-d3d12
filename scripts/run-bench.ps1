# Runs the isolated D3D12 benches (vega/DepthColorProbe.cs) against a given proxy DLL.
# Usage (PowerShell 7 recommended):
#   pwsh -File scripts/run-bench.ps1 -Proxy bld\d3d12.dll                 # Agility SDK 1.619 from the game folder
#   pwsh -File scripts/run-bench.ps1 -Proxy bld\d3d12.dll -SystemDebug    # system D3D12 + debug layer
#   pwsh -File scripts/run-bench.ps1 -Proxy bld\d3d12.dll -Only depth     # one bench: streaming, compute, partial, placed, depth
# Does not touch the game or any Windows setting.
param([Parameter(Mandatory)][string]$Proxy, [switch]$SystemDebug, [string]$Only = '',
      [string]$AgilityDir = 'C:\XboxGames\Forza Horizon 6\Content\d3d12\')
$ErrorActionPreference = 'Stop'
$Proxy = (Resolve-Path -LiteralPath $Proxy).Path
$env:VEGA_ONLY = $Only
$sdk = if ($SystemDebug) { '' } else { $AgilityDir }
Write-Output ("DLL {0} SHA256 {1} SAC={2}" -f $Proxy, (Get-FileHash -LiteralPath $Proxy).Hash,
    (Get-ItemPropertyValue -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' -Name VerifiedAndReputablePolicyState))
Add-Type -Path (Join-Path (Split-Path -Parent $PSScriptRoot) 'vega\DepthColorProbe.cs') -CompilerOptions '/unsafe'
[DepthColorProbe]::Run($Proxy, $sdk)
