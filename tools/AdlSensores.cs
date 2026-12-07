// Lectura pasiva de sensores de la GPU AMD mediante la ADL del controlador (atiadlxx.dll).
// Solo consulta: no cambia frecuencias, voltajes ni ningún ajuste (no usa funciones *_Set).
using System;
using System.Runtime.InteropServices;

public static class AdlSensores {
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr Malloc(int size);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Main_Control_Create(Malloc cb, int enumConnected, out IntPtr ctx);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Main_Control_Destroy(IntPtr ctx);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Adapter_NumberOfAdapters_Get(IntPtr ctx, out int n);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Adapter_Active_Get(IntPtr ctx, int index, out int active);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Overdrive_Caps(IntPtr ctx, int index, out int supported, out int enabled, out int version);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_New_QueryPMLogData_Get(IntPtr ctx, int index, IntPtr output);
    [DllImport("atiadlxx.dll", CallingConvention = CallingConvention.Cdecl)] static extern int ADL2_Overdrive5_CurrentActivity_Get(IntPtr ctx, int index, ref Actividad a);

    [StructLayout(LayoutKind.Sequential)] public struct Actividad {
        public int iSize, iEngineClock, iMemoryClock, iVddc, iActivityPercent, iCurrentPerformanceLevel, iCurrentBusSpeed, iCurrentBusLanes, iMaximumBusLanes, iReserved;
    }

    static readonly Malloc asignar = size => Marshal.AllocHGlobal(size);
    static IntPtr ctx = IntPtr.Zero;
    public static int Adaptador = -1;
    public static int VersionOverdrive;
    const int Sensores = 256;

    // Nombres de ADLSensorType (adl_defines.h) para los índices más usados.
    public static string Nombre(int i) {
        switch (i) {
            case 1: return "gfx_mhz"; case 2: return "mem_mhz"; case 3: return "soc_mhz";
            case 8: return "temp_borde_c"; case 17: return "soc_w"; case 19: return "act_gfx_pct"; case 20: return "act_mem_pct";
            case 21: return "gfx_mv"; case 23: return "asic_w"; case 27: return "temp_hotspot_c"; case 28: return "temp_gfx_c";
            case 29: return "temp_soc_c"; case 30: return "gfx_w"; case 32: return "temp_cpu_c"; case 33: return "cpu_w"; case 34: return "cpu_mhz";
            default: return "s" + i;
        }
    }

    public static string Iniciar() {
        if (ADL2_Main_Control_Create(asignar, 1, out ctx) != 0) return "ADL no disponible";
        int n; ADL2_Adapter_NumberOfAdapters_Get(ctx, out n);
        for (int i = 0; i < n; i++) {
            int activo; if (ADL2_Adapter_Active_Get(ctx, i, out activo) != 0 || activo == 0) continue;
            int s, e, v; if (ADL2_Overdrive_Caps(ctx, i, out s, out e, out v) == 0) VersionOverdrive = v;
            Adaptador = i; break;
        }
        return Adaptador < 0 ? "sin adaptador activo" : "adaptador ADL " + Adaptador + ", Overdrive " + VersionOverdrive;
    }

    // Devuelve pares (índice, valor) de los sensores soportados; vacío si PMLog no está disponible.
    public static int[] Leer() {
        int bytes = 4 + Sensores * 8;
        IntPtr buf = Marshal.AllocHGlobal(bytes);
        try {
            for (int k = 0; k < bytes; k += 4) Marshal.WriteInt32(buf, k, 0);
            Marshal.WriteInt32(buf, 0, bytes);
            if (ADL2_New_QueryPMLogData_Get(ctx, Adaptador, buf) != 0) return new int[0];
            var r = new System.Collections.Generic.List<int>();
            for (int i = 0; i < Sensores; i++) {
                if (Marshal.ReadInt32(buf, 4 + i * 8) == 0) continue;
                r.Add(i); r.Add(Marshal.ReadInt32(buf, 8 + i * 8));
            }
            return r.ToArray();
        } finally { Marshal.FreeHGlobal(buf); }
    }

    // Alternativa Overdrive 5: reloj del motor en MHz y actividad en %.
    public static int[] Actividad5() {
        var a = new Actividad(); a.iSize = Marshal.SizeOf(typeof(Actividad));
        if (ADL2_Overdrive5_CurrentActivity_Get(ctx, Adaptador, ref a) != 0) return new int[0];
        return new[] { a.iEngineClock / 100, a.iMemoryClock / 100, a.iActivityPercent, a.iCurrentPerformanceLevel };
    }

    public static void Cerrar() { if (ctx != IntPtr.Zero) ADL2_Main_Control_Destroy(ctx); ctx = IntPtr.Zero; }
}
