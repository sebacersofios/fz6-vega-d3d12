using System;
using System.Runtime.InteropServices;

// Capability check only (no proxy): can a reserved BC7 texture be created with
// ALLOW_SIMULTANEOUS_ACCESS and initial state COMMON on the Vega driver?
public static unsafe class ReservedProbe
{
    [StructLayout(LayoutKind.Sequential)]
    private struct ResourceDesc
    {
        public int Dimension;
        public ulong Alignment, Width;
        public uint Height;
        public ushort Arrays, Mips;
        public int Format;
        public uint Samples, Quality;
        public int Layout;
        public uint Flags;
    }
    [DllImport("d3d12.dll", ExactSpelling=true)]
    private static extern int D3D12CreateDevice(nint adapter, int level, Guid* iid, nint* device);
    private static void* Slot(nint p,int index) => ((void**)(*(nint*)p))[index];

    public static string Run()
    {
        Guid deviceIid=new Guid("189819f1-1db6-4b57-be54-1821339b85f7");
        nint device=0;
        int hr=D3D12CreateDevice(0,0xc000,&deviceIid,&device);
        if (hr<0) return $"D3D12CreateDevice 0x{hr:x8}";
        var result="";
        try {
            Guid resIid=new Guid("696442be-a72e-4059-bc79-5b5c98040fad");
            var create=(delegate* unmanaged<nint,ResourceDesc*,int,nint,Guid*,nint*,int>)Slot(device,30);
            foreach (uint flags in new uint[]{0u,0x20u}) {
                foreach (int format in new[]{98,72}) {
                    var desc=new ResourceDesc{Dimension=3,Width=1024,Height=1024,Arrays=1,Mips=11,Format=format,Samples=1,Layout=2,Flags=flags};
                    nint res=0;
                    int r=create(device,&desc,0,0,&resIid,&res);
                    result+=$"reserved format={format} flags=0x{flags:x} state=COMMON -> 0x{r:x8}\n";
                    if (res!=0) Marshal.Release(res);
                }
            }
        } finally { Marshal.Release(device); }
        return result;
    }
}
