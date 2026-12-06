# Mide el costo por línea del registro detallado del proxy con la misma secuencia que log():
# fopen("ab") del CRT universal + escritura + fflush por línea, bajo un lock. No usa la DLL del
# parche ni el juego. Uso: costo-registro.ps1 [-Lineas 50000] [-Hilos 1]
param([int]$Lineas = 50000, [int]$Hilos = 1)
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices; using System.Diagnostics; using System.Threading;
public static class CostoRegistro {
    [DllImport("ucrtbase.dll", CharSet=CharSet.Unicode, CallingConvention=CallingConvention.Cdecl)] static extern IntPtr _wfopen(string f, string m);
    [DllImport("ucrtbase.dll", CharSet=CharSet.Ansi, CallingConvention=CallingConvention.Cdecl)] static extern int fputs(string s, IntPtr f);
    [DllImport("ucrtbase.dll", CallingConvention=CallingConvention.Cdecl)] static extern int fflush(IntPtr f);
    [DllImport("ucrtbase.dll", CallingConvention=CallingConvention.Cdecl)] static extern int fclose(IntPtr f);
    static readonly object Bloqueo = new object();
    public static string Medir(string ruta, int lineas, int hilos) {
        IntPtr f = _wfopen(ruta, "ab");
        string texto = "51356406 tid=19408 CreatePlacedResource2 native placed resource dim=3 format=27 layout=-1 legacy=0 flags=5 samples=1 hr=00000000\n";
        long[] peor = new long[hilos]; var hs = new Thread[hilos];
        var reloj = Stopwatch.StartNew();
        for (int h = 0; h < hilos; h++) { int id = h; hs[h] = new Thread(() => {
            var t = new Stopwatch();
            for (int i = 0; i < lineas / hilos; i++) { t.Restart(); lock (Bloqueo) { fputs(texto, f); fflush(f); } if (t.ElapsedTicks > peor[id]) peor[id] = t.ElapsedTicks; }
        }); hs[h].Start(); }
        foreach (var t in hs) t.Join();
        reloj.Stop(); fclose(f);
        double total = reloj.Elapsed.TotalMilliseconds; long p = 0; foreach (var x in peor) p = Math.Max(p, x);
        return String.Format(System.Globalization.CultureInfo.InvariantCulture,
            "lineas={0} hilos={1} total_ms={2:F1} us_por_linea={3:F2} peor_espera_ms={4:F2}", lineas, hilos, total, total * 1000 / lineas, p * 1000.0 / Stopwatch.Frequency);
    }
}
'@
$ruta = Join-Path ([IO.Path]::GetTempPath()) ('fz6-costo-registro-{0}.log' -f [guid]::NewGuid().ToString('N'))
try { [CostoRegistro]::Medir($ruta, $Lineas, $Hilos) } finally { Remove-Item -LiteralPath $ruta -Force -ErrorAction SilentlyContinue }
