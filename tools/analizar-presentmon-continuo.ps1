# Recorta una grabación continua de PresentMon (presentmon-continuo.csv, con --v2_metrics --date_time) por las
# corridas anotadas en marcas.csv (etiqueta,inicio,fin en hora local) y calcula, por corrida: FPS, percentiles
# del tiempo por cuadro, desviación estándar, GPUTime, GPUBusy y modo de presentación. Solo lee archivos.
# -OffsetH: horas que hay que sumar a CPUStartDateTime para llevarla a la hora local de marcas.csv. En el equipo
#  de prueba PresentMon la escribió con un desfase de horas enteras; verificalo comparando la primera fila con
#  la hora en que se abrió el juego.
# Uso: .\analizar-presentmon-continuo.ps1 -Carpeta <carpeta de la sesión> [-OffsetH <horas>] [-Proceso forzahorizon6.exe]
param([Parameter(Mandatory)][Alias('d')][string]$Carpeta, [double]$OffsetH = 0, [string]$Proceso = 'forzahorizon6.exe')
$d = $Carpeta
$inv=[Globalization.CultureInfo]::InvariantCulture
$marcas = Import-Csv "$d\marcas.csv" | ? { $_.fin } | % { [pscustomobject]@{E=$_.etiqueta; A=[datetime]::Parse($_.inicio,$inv); B=[datetime]::Parse($_.fin,$inv)} }
$r = New-Object IO.StreamReader "$d\presentmon-continuo.csv"; $h = $r.ReadLine().TrimStart([char]0xFEFF).Split(',')
$ix=@{}; for($i=0;$i -lt $h.Count;$i++){$ix[$h[$i]]=$i}
$filas = New-Object Collections.Generic.List[object]
while (($l=$r.ReadLine()) -ne $null) { $c=$l.Split(','); if ($c[0] -ne $Proceso) { continue }
  $t=[datetime]::ParseExact($c[$ix.CPUStartDateTime].Split('.')[0],'yyyy-M-d HH:mm:ss',$inv).AddHours($OffsetH)
  $filas.Add([pscustomobject]@{T=$t; Modo=$c[$ix.PresentMode]; FT=[double]::Parse($c[$ix.FrameTime],$inv); GT=[double]::Parse($c[$ix.GPUTime],$inv); GB=[double]::Parse($c[$ix.GPUBusy],$inv); Tear=$c[$ix.AllowsTearing]; Sync=$c[$ix.SyncInterval]}) }
$r.Close()
"Filas: $($filas.Count)  desde $($filas[0].T) hasta $($filas[$filas.Count-1].T)"
"Modos totales: " + (($filas | Group-Object Modo | % { "$($_.Name)=$($_.Count)" }) -join '; ')
foreach ($m in $marcas) { $s=@($filas | ? { $_.T -ge $m.A -and $_.T -le $m.B }); if (-not $s.Count) { continue }
  $ft=@($s.FT | sort); $p50=$ft[[int]($ft.Count*0.5)]; $p99=$ft[[int]($ft.Count*0.99)]; $p999=$ft[[int]($ft.Count*0.999)]
  $prom=($s.FT|measure -Average).Average; $gt=($s.GT|measure -Average).Average; $gb=($s.GB|measure -Average).Average
  $var = [math]::Sqrt((($s.FT | % { ($_-$prom)*($_-$prom) }) | measure -Sum).Sum / $s.Count)
  $modos=(($s | Group-Object Modo | % { "$($_.Name)=$($_.Count)" }) -join ' ')
  '{0,-30} n={1,5} FPS={2,5:N1} ft_p50={3,5:N1} p99={4,5:N1} p99.9={5,6:N1} sd={6,4:N1} GPUTime={7,5:N1} GPUBusy={8,5:N1} sync={9} tear={10} {11}' -f $m.E,$s.Count,(1000/$prom),$p50,$p99,$p999,$var,$gt,$gb,$s[0].Sync,$s[0].Tear,$modos }
