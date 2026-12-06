param([switch]$SystemDebug)

$ErrorActionPreference = 'Stop'
$key = 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy'
$sac = Get-ItemPropertyValue -LiteralPath $key -Name VerifiedAndReputablePolicyState
Write-Output "Smart App Control (VerifiedAndReputablePolicyState): $sac"

$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'bld'
$proxy = Join-Path $build 'd3d12.dll'
$sdk = if ($SystemDebug) { '' } else { 'C:\XboxGames\Forza Horizon 6\Content\d3d12\' }
Get-FileHash -LiteralPath $proxy -Algorithm SHA256
$platform = Get-ChildItem -LiteralPath (Join-Path $env:ProgramData 'Microsoft\Windows Defender\Platform') -Directory |
    Where-Object Name -Match '^\d' | Sort-Object {[version]($_.Name.Split('-')[0])} -Descending | Select-Object -First 1
& (Join-Path $platform.FullName 'MpCmdRun.exe') -Scan -ScanType 3 -File $proxy -DisableRemediation
if ($LASTEXITCODE -ne 0) { throw 'Defender no confirmó un análisis limpio.' }

Add-Type -Path (Join-Path $repo 'vega\DepthColorProbe.cs') -CompilerOptions '/unsafe'
Write-Output "PID del banco: $PID"
[DepthColorProbe]::Run($proxy,$sdk)
