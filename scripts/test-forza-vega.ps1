param(
    [Parameter(Mandatory)][ValidatePattern('^[A-Fa-f0-9]{64}$')][string]$Hash,
    [Parameter(Mandatory)][ValidateRange(1,99)][int]$Attempt,
    [ValidateRange(60,3600)][int]$Seconds = 200
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$results = Join-Path $repo 'out'
New-Item -ItemType Directory -Path $results -Force | Out-Null
$game = 'C:\XboxGames\Forza Horizon 6\Content'
$target = Join-Path $game 'd3d12.dll'
$source = Join-Path $repo 'bld\d3d12.dll'
$manifest = ([xml](Get-Content -LiteralPath (Join-Path $game 'appxmanifest.xml') -Raw)).Package
$package = 'Microsoft.ForteBaseGame_8wekyb3d8bbwe!Forzahorizon6'
$packageBinary = Join-Path $env:ProgramFiles "WindowsApps\Microsoft.ForteBaseGame_$($manifest.Identity.Version)_x64__8wekyb3d8bbwe\forzahorizon6.exe"
$gamePaths = @((Join-Path $game 'forzahorizon6.exe'), $packageBinary)
$journal = Join-Path $results "prueba-vega-mosaicos-$Attempt.txt"
$proxyArchive = Join-Path $results "d3d12-vega-mosaicos-$Attempt.log"
$stopFile = Join-Path $results "forza-vega-mosaicos-$Attempt.stop"
$sacKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy'

function SacState { (Get-ItemProperty -LiteralPath $sacKey -Name VerifiedAndReputablePolicyState).VerifiedAndReputablePolicyState }
function Record([string]$message) {
    $line = '{0:o}  {1}' -f [DateTimeOffset]::Now, $message
    Add-Content -LiteralPath $journal -Value $line -Encoding utf8
    Write-Host $line
}
function TrialGame {
    Get-Process -Name forzahorizon6 -ErrorAction SilentlyContinue | Where-Object {
        $_.StartTime -ge $launched -and $_.Path -in $gamePaths
    }
}

$sacInitial = SacState
if ($manifest.Identity.Name -ne 'Microsoft.ForteBaseGame' -or
    (Get-Process -Name forzahorizon6 -ErrorAction SilentlyContinue) -or (Test-Path -LiteralPath $target) -or
    (Test-Path -LiteralPath $stopFile) -or ((Get-Item -LiteralPath $game).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'El estado inicial no admite la prueba reversible.'
}
if ((Get-FileHash -LiteralPath $source).Hash -ine $Hash) { throw 'Hash distinto de la compilación validada.' }
[IO.File]::Open($journal,[IO.FileMode]::CreateNew).Dispose()
$temp = Join-Path $results ('forza-vega-' + [Guid]::NewGuid().ToString('N') + '.tmp')
$installed = $false
$launched = $null
$gamePid = $null
try {
    [IO.File]::Copy($source,$temp,$false)
    [IO.File]::Move($temp,$target)
    $installed = $true
    if ((Get-FileHash -LiteralPath $target).Hash -ine $Hash) { throw 'Error de integridad al copiar.' }
    Record "Agregada d3d12.dll. Destino antes ausente. SHA-256 $Hash. Smart App Control: $sacInitial."
    $launched = Get-Date
    Start-Process -FilePath (Join-Path $env:windir 'explorer.exe') -ArgumentList "shell:AppsFolder\$package"
    $lastState = ''
    $result = 'Fin del plazo sin confirmar el menú.'
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $notRespondingAt = $null
    while ($timer.Elapsed.TotalSeconds -lt $Seconds) {
        if (Test-Path -LiteralPath $stopFile -PathType Leaf) { $result = Get-Content -LiteralPath $stopFile -TotalCount 1; break }
        if ((SacState) -ne $sacInitial) { $result = 'Se detectó un cambio en Smart App Control.'; break }
        $process = TrialGame | Select-Object -First 1
        if ($process) {
            $gamePid = $process.Id
            $state = "PID=$gamePid; responde=$($process.Responding); ventana=$($process.MainWindowTitle)"
            if ($state -ne $lastState) { Record $state; $lastState=$state }
            if ($process.MainWindowHandle -and !$process.Responding) {
                if ($null -eq $notRespondingAt) { $notRespondingAt = $timer.Elapsed.TotalSeconds }
                if ($timer.Elapsed.TotalSeconds - $notRespondingAt -ge 90) { $result = 'Forza dejó de responder.'; break }
            } else { $notRespondingAt = $null }
        } elseif ($gamePid) { $result = 'El proceso de Forza terminó por sí solo.'; break }
        Start-Sleep -Milliseconds 1000
    }
    Record $result
} finally {
    try {
        if ($launched) {
            foreach ($process in (TrialGame)) {
                $gamePid = $process.Id
                if ($process.CloseMainWindow()) { $null = $process.WaitForExit(1500) }
                if (!$process.HasExited) { $process.Kill(); $null = $process.WaitForExit(5000) }
                if (!$process.HasExited) { throw 'El proceso de la prueba permanece abierto.' }
            }
        }
    } finally {
        if ($installed -and (Test-Path -LiteralPath $target -PathType Leaf)) {
            if (((Get-Item -LiteralPath $target).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                ((Get-FileHash -LiteralPath $target).Hash -ine $Hash)) { throw 'La copia instalada cambió; requiere revisión.' }
            Remove-Item -LiteralPath $target
        }
        if (Test-Path -LiteralPath $target) { throw 'La copia permanece en el juego.' }
        if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
        if (Test-Path -LiteralPath $stopFile) { Remove-Item -LiteralPath $stopFile }
        Record "Reversión verificada. Smart App Control: $(SacState)."
    }
    if ($gamePid) {
        $proxyLog = Join-Path ([IO.Path]::GetTempPath()) "fz6-vega-$gamePid.log"
        if (Test-Path -LiteralPath $proxyLog -PathType Leaf) {
            [IO.File]::Copy($proxyLog,$proxyArchive,$false)
            Record "Registro de Direct3D archivado: $proxyArchive"
        } else { Record 'El proceso de Forza no generó registro del proxy.' }
    }
}
