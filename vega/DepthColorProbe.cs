using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

// Independent Direct3D caller. Only the patch is loaded as an external DLL.
public static unsafe class DepthColorProbe
{
    private const int ShaderResource = 6, CopySource = 7, Undefined = -1;
    private const uint Pixel = 0x10, All = 1, Copy = 0x200;
    private const uint ShaderAccess = 0x80, CopySourceAccess = 0x800, NoAccess = 0x80000000;
    private static readonly Guid Resource = new Guid("696442be-a72e-4059-bc79-5b5c98040fad");

    [StructLayout(LayoutKind.Sequential)]
    private struct HeapProperties { public int Type, Page, Pool; public uint Creation, Visible; }
    [StructLayout(LayoutKind.Sequential)]
    private struct HeapDesc { public ulong Size; public HeapProperties Props; public ulong Alignment; public uint Flags; }
    [StructLayout(LayoutKind.Sequential)]
    private struct ResourceDesc
    {
        public int Dimension;
        public ulong Alignment, Width;
        public uint Height;
        public ushort Arrays, Mips;
        public int Format;
        public uint Samples, Quality, Layout, Flags, SamplerWidth, SamplerHeight, SamplerDepth;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct TextureBarrier
    {
        public uint SyncBefore, SyncAfter, AccessBefore, AccessAfter;
        public int Before, After;
        public nint Resource;
        public uint Subresource, Mips, Array, Arrays, Plane, Planes, Flags;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct Group { public uint Type, Count; public TextureBarrier* Barriers; }
    [StructLayout(LayoutKind.Sequential)]
    private struct GlobalBarrier { public uint SyncBefore, SyncAfter, AccessBefore, AccessAfter; }
    [StructLayout(LayoutKind.Explicit, Size=48)]
    private struct Location
    {
        [FieldOffset(0)] public nint Resource;
        [FieldOffset(8)] public int Type;
        [FieldOffset(16)] public ulong Offset;
        [FieldOffset(24)] public int Format;
        [FieldOffset(28)] public uint Width;
        [FieldOffset(32)] public uint Height;
        [FieldOffset(36)] public uint Depth;
        [FieldOffset(40)] public uint Pitch;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct QueueDesc { public int Type, Priority, Flags; public uint Node; }
    [StructLayout(LayoutKind.Sequential)]
    private struct Message { public int Category, Severity, Id; public nint Text; public nuint Bytes; }

    [DllImport("dxgi.dll", ExactSpelling=true)]
    private static extern int CreateDXGIFactory1(Guid* iid, nint* factory);
    [DllImport("d3d12.dll", ExactSpelling=true)]
    private static extern int D3D12GetDebugInterface(Guid* iid, nint* debug);

    private static void* Slot(nint p,int index) => ((void**)(*(nint*)p))[index];
    private static void Check(int hr,string stage)
    {
        if (hr<0) throw new InvalidOperationException($"{stage}: 0x{hr:x8}");
    }
    private static nint OpenAdapter()
    {
        Guid iid=new Guid("770aae78-f26f-4dba-a829-253c83d1b387");
        nint factory=0;
        Check(CreateDXGIFactory1(&iid,&factory),"CreateDXGIFactory1");
        nint find=0;
        try {
            var adapters=(delegate* unmanaged<nint,uint,nint*,int>)Slot(factory,12);
            byte* desc=stackalloc byte[320];
            for (uint i=0;;i++) {
                int hr=adapters(factory,i,&find);
                if (hr==unchecked((int)0x887a0002)) break;
                Check(hr,"EnumAdapters1");
                try {
                    Check(((delegate* unmanaged<nint,byte*,int>)Slot(find,10))(find,desc),"GetDesc1");
                    if (*(uint*)(desc+256)==0x1002 && *(uint*)(desc+260)==0x1638 && (*(uint*)(desc+304)&2)==0) {
                        nint match=find;
                        find=0;
                        return match;
                    }
                } finally { if(find!=0) Marshal.Release(find); find=0; }
            }
        } finally { Marshal.Release(factory); }
        throw new InvalidOperationException("No se encontró la Vega 1002:1638 física.");
    }

    private static nint OpenDevice(nint proxy,nint adapter,string sdk)
    {
        nint config=0, factory=0, device=0;
        Guid deviceIid=new Guid("517f8718-aa66-49f9-b02b-a7ab89c06031");
        if (string.IsNullOrEmpty(sdk)) {
            var create=(delegate* unmanaged<nint,int,Guid*,nint*,int>)NativeLibrary.GetExport(proxy,"D3D12CreateDevice");
            Check(create(adapter,0xc100,&deviceIid,&device),"Dispositivo Vega con runtime del sistema");
            return device;
        }
        Guid clsid=new Guid("7cda6aca-a03e-49c8-9458-0334d20e07ce");
        Guid sdkIid=new Guid("8aaf9303-ad25-48b9-9a57-d9c37e009d9f");
        var get=(delegate* unmanaged<Guid*,Guid*,nint*,int>)NativeLibrary.GetExport(proxy,"D3D12GetInterface");
        Check(get(&clsid,&sdkIid,&config),"D3D12GetInterface del proxy");
        nint path=Marshal.StringToCoTaskMemAnsi(sdk);
        try {
            Guid factoryIid=new Guid("61f307d3-d34e-4e7c-8374-3ba4de23cccb");
            Check(((delegate* unmanaged<nint,uint,nint,Guid*,nint*,int>)Slot(config,4))(config,619,path,&factoryIid,&factory),"Fábrica Agility 619");
            Check(((delegate* unmanaged<nint,nint,int,Guid*,nint*,int>)Slot(factory,9))(factory,adapter,0xc100,&deviceIid,&device),"Dispositivo Vega");
            return device;
        } finally {
            if(factory!=0) Marshal.Release(factory);
            Marshal.Release(config);
            Marshal.FreeCoTaskMem(path);
        }
    }

    private static nint Keep(List<nint> objects,int result,nint p,string stage)
    {
        Check(result,stage);
        if(p==0) throw new InvalidOperationException(stage+": resultado sin objeto COM");
        objects.Add(p);
        return p;
    }

    private const int CopyDest = 8;
    private const uint CopyDestAccess = 0x400;
    private static byte Pattern(int row,int offset) => (byte)((row*7+offset*13+1)&0xff);

    private static void RunAlias(nint device,bool depth,bool initialUndefined=false,bool renderTarget=false)
    {
        const int width=64, pitch=256, bytes=pitch*width;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=1<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=depth||renderTarget?0x84u:0x44u};
            Guid iid=new Guid("6b3b2502-6e51-45b3-90ee-9884265e8df3");
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"CreateHeap");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=1,Format=depth?19:54,Samples=1,Flags=depth?2u:renderTarget?5u:4u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,initialUndefined?Undefined:ShaderResource,0,0,0,&iid,&p),p,"CreatePlacedResource2");
            iid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
            nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,0,&iid,&p),p,"CreateCommandAllocator");
            iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
            nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,0,allocator,0,&iid,&p),p,"CreateCommandList");
            TextureBarrier* items=stackalloc TextureBarrier[4];
            items[0]=new TextureBarrier{SyncBefore=All,SyncAfter=Pixel,AccessBefore=NoAccess,AccessAfter=ShaderAccess,Before=Undefined,
                After=ShaderResource,Resource=texture,Subresource=uint.MaxValue,Flags=1};
            items[1]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=All,AccessBefore=ShaderAccess,AccessAfter=NoAccess,Before=ShaderResource,
                After=Undefined,Resource=texture,Subresource=uint.MaxValue};
            items[2]=items[0];
            items[3]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=Copy,AccessBefore=ShaderAccess,AccessAfter=CopyDestAccess,
                Before=ShaderResource,After=CopyDest,Resource=texture,Subresource=uint.MaxValue};
            var group=new Group{ Type=1, Count=depth?3u:4u, Barriers=items };
            ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&group);
            GlobalBarrier* global=stackalloc GlobalBarrier[1];
            global[0]=new GlobalBarrier{SyncBefore=All,SyncAfter=All,AccessBefore=0,AccessAfter=0};
            var full=new Group{ Type=0, Count=1, Barriers=(TextureBarrier*)global };
            ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&full);

            nint readback=0;
            if (!depth) {
                // After activation the contents are undefined; write a known pattern and read it back.
                var uploadProps=new HeapProperties{Type=2,Creation=1,Visible=1};
                var buffer=new ResourceDesc{Dimension=1,Width=bytes,Height=1,Arrays=1,Mips=1,Samples=1,Layout=1};
                iid=Resource;
                nint upload=Keep(objects,((delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,uint,nint,Guid*,nint*,int>)Slot(device,27))
                    (device,&uploadProps,0,&buffer,0xac3,0,&iid,&p),p,"CreateCommittedResource de subida");
                byte* fill=null;
                Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(upload,8))(upload,0,0,&fill),"Map upload");
                for(int row=0;row<width;row++) for(int offset=0;offset<pitch;offset++) fill[row*pitch+offset]=Pattern(row,offset);
                ((delegate* unmanaged<nint,uint,nint,void>)Slot(upload,9))(upload,0,0);
                var src=new Location{Resource=upload,Type=1,Format=54,Width=width,Height=width,Depth=1,Pitch=pitch};
                var dst=new Location{Resource=texture};
                ((delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16))(list,&dst,0,0,0,&src,0);
                TextureBarrier* rewrite=stackalloc TextureBarrier[1];
                rewrite[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopyDestAccess,
                    Before=CopyDest,After=CopyDest,Resource=texture,Subresource=uint.MaxValue};
                var waw=new Group{ Type=1, Count=1, Barriers=rewrite };
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&waw);
                ((delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16))(list,&dst,0,0,0,&src,0);
                TextureBarrier* toSource=stackalloc TextureBarrier[1];
                toSource[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopySourceAccess,
                    Before=CopyDest,After=CopySource,Resource=texture,Subresource=uint.MaxValue};
                var second=new Group{ Type=1, Count=1, Barriers=toSource };
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&second);
                var props=new HeapProperties{Type=3,Creation=1,Visible=1};
                iid=Resource;
                readback=Keep(objects,((delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,uint,nint,Guid*,nint*,int>)Slot(device,27))
                    (device,&props,0,&buffer,0x400,0,&iid,&p),p,"CreateCommittedResource de lectura");
                var from=new Location{Resource=texture};
                var to=new Location{Resource=readback,Type=1,Format=54,Width=width,Height=width,Depth=1,Pitch=pitch};
                ((delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16))(list,&to,0,0,0,&from,0);
            }
            Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),"Close del lote de aliasing");
            iid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
            var queueDesc=new QueueDesc();
            nint queue=Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&queueDesc,&iid,&p),p,"CreateCommandQueue");
            iid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
            nint fence=Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,"CreateFence");
            ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,1,&list);
            Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,1),"Signal del lote");
            var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
            var timer=Stopwatch.StartNew();
            while (complete(fence)<1 && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
            Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason");
            if (complete(fence)!=1) throw new InvalidOperationException("El lote no completó su cerca GPU.");
            if (!depth) {
                byte* mapped=null;
                Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(readback,8))(readback,0,0,&mapped),"Map readback");
                try {
                    for(int row=0;row<width;row++) for(int offset=0;offset<width*2;offset++)
                        if(mapped[row*pitch+offset]!=Pattern(row,offset)) throw new InvalidOperationException("R16_FLOAT: el patrón escrito tras la activación no coincide.");
                } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(readback,9))(readback,0,0); }

                Check(((delegate* unmanaged<nint,int>)Slot(allocator,8))(allocator),"Reset del allocator tras la cerca");
                Check(((delegate* unmanaged<nint,nint,nint,int>)Slot(list,10))(list,allocator,0),"Reset de primera lista");
                items[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Pixel,AccessBefore=CopySourceAccess,AccessAfter=ShaderAccess,
                    Before=CopySource,After=ShaderResource,Resource=texture,Subresource=uint.MaxValue};
                group.Count=1;
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&group);
                Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),"Close de la lista que restablece lectura");
                iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
                nint reactivate=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))
                    (device,0,0,allocator,0,&iid,&p),p,"Lista de reactivación");
                items[0]=items[2];
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(reactivate,80))(reactivate,1,&group);
                Check(((delegate* unmanaged<nint,int>)Slot(reactivate,9))(reactivate),"Close de la lista de reactivación");
                nint* batch=stackalloc nint[2]{list,reactivate};
                ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,2,batch);
                Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,2),"Signal tras dos listas enlazadas");
                timer.Restart();
                while (complete(fence)<2 && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
                Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason tras dos listas");
                if (complete(fence)!=2) throw new InvalidOperationException("Dos listas de aliasing no completaron su cerca.");
                Console.WriteLine("PASS Vega: dos listas en un lote; la segunda reactivó la textura (lista de corrección de estado)");
            }
            Console.WriteLine(depth ? "PASS Vega: descarte y reactivación de profundidad en un lote, con barrera global completa" :
                (renderTarget ? "PASS Vega: R16_FLOAT render target, DiscardResource de activación y patrón de 8192 bytes comprobado" : "PASS Vega: R16_FLOAT UAV, activación sin copia, copias con barrera COPY_DEST->COPY_DEST y patrón de 8192 bytes comprobado"));
            if(initialUndefined) Console.WriteLine("PASS Vega: textura colocada con estado inicial UNDEFINED y activación real");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Same shape the game rejected in attempts 12-14: 4x MSAA placed RT (R11G11B10) or DS created
    // with an explicit layout, deactivated, reactivated from UNDEFINED with DISCARD, cleared and
    // moved to SHADER_RESOURCE; a second list reactivates it from the published state.
    private static void RunMsaa(nint device,bool depth)
    {
        const int width=64;
        const int RenderTargetLayout=2, DepthWriteLayout=4;
        const uint RenderTargetSync=0x40, DepthSync=0x20, RenderTargetAccess=8, DepthWriteAccess=0x20;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=8u<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Alignment=4u<<20,Flags=0x84u};
            Guid iid=new Guid("6b3b2502-6e51-45b3-90ee-9884265e8df3");
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"CreateHeap MSAA");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=1,Format=depth?40:26,Samples=4,Flags=depth?2u:1u};
            int layout=depth?DepthWriteLayout:RenderTargetLayout;
            uint sync=depth?DepthSync:RenderTargetSync, access=depth?DepthWriteAccess:RenderTargetAccess;
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,layout,0,0,0,&iid,&p),p,"CreatePlacedResource2 MSAA 4x");
            var heapDesc=stackalloc uint[4]{depth?3u:2u,1,0,0};
            iid=new Guid("8efb471d-616c-4f49-90f7-127bb763fa51");
            nint views=Keep(objects,((delegate* unmanaged<nint,uint*,Guid*,nint*,int>)Slot(device,14))(device,heapDesc,&iid,&p),p,"CreateDescriptorHeap");
            nint handle=0;
            ((delegate* unmanaged<nint,nint*,nint*>)Slot(views,9))(views,&handle);
            ((delegate* unmanaged<nint,nint,nint,nint,void>)Slot(device,depth?21:20))(device,texture,0,handle);
            iid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
            nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,0,&iid,&p),p,"CreateCommandAllocator");
            iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
            nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,0,allocator,0,&iid,&p),p,"CreateCommandList");
            iid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
            var queueDesc=new QueueDesc();
            nint queue=Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&queueDesc,&iid,&p),p,"CreateCommandQueue");
            iid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
            nint fence=Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,"CreateFence");
            var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
            var barrier=(delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80);
            TextureBarrier* items=stackalloc TextureBarrier[2];
            float* color=stackalloc float[4]{0.25f,0.5f,0.75f,1f};
            for (ulong round=1;round<=2;round++) {
                int before=round==1?layout:ShaderResource;
                uint beforeSync=round==1?sync:Pixel, beforeAccess=round==1?access:ShaderAccess;
                items[0]=new TextureBarrier{SyncBefore=beforeSync,SyncAfter=0,AccessBefore=beforeAccess,AccessAfter=NoAccess,
                    Before=before,After=Undefined,Resource=texture,Subresource=uint.MaxValue};
                items[1]=new TextureBarrier{SyncBefore=All,SyncAfter=sync,AccessBefore=NoAccess,AccessAfter=access,
                    Before=Undefined,After=layout,Resource=texture,Subresource=uint.MaxValue,Flags=1};
                var activate=new Group{Type=1,Count=2,Barriers=items};
                barrier(list,1,&activate);
                if (depth) ((delegate* unmanaged<nint,nint,uint,float,byte,uint,nint,void>)Slot(list,47))(list,handle,3,1f,0,0,0);
                else ((delegate* unmanaged<nint,nint,float*,uint,nint,void>)Slot(list,48))(list,handle,color,0,0);
                TextureBarrier* read=stackalloc TextureBarrier[1];
                read[0]=new TextureBarrier{SyncBefore=sync,SyncAfter=Pixel,AccessBefore=access,AccessAfter=ShaderAccess,
                    Before=layout,After=ShaderResource,Resource=texture,Subresource=uint.MaxValue};
                var toRead=new Group{Type=1,Count=1,Barriers=read};
                barrier(list,1,&toRead);
                Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),$"Close de la lista MSAA (ronda {round})");
                ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,1,&list);
                Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,round),"Signal MSAA");
                var timer=Stopwatch.StartNew();
                while (complete(fence)<round && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
                Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason MSAA");
                if (complete(fence)!=round) throw new InvalidOperationException("La lista MSAA no completó su cerca GPU.");
                Check(((delegate* unmanaged<nint,int>)Slot(allocator,8))(allocator),"Reset del allocator MSAA");
                Check(((delegate* unmanaged<nint,nint,nint,int>)Slot(list,10))(list,allocator,0),"Reset de la lista MSAA");
            }
            Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),"Close final MSAA");
            Console.WriteLine(depth ? "PASS Vega: profundidad MSAA 4x colocada con layout inicial, UNDEFINED->DEPTH_WRITE con DISCARD, limpieza y reactivación desde el estado publicado" :
                "PASS Vega: render target R11G11B10 MSAA 4x colocado con layout inicial, UNDEFINED->RENDER_TARGET con DISCARD, limpieza y reactivación desde el estado publicado");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Per-subresource tracking (rev 7k), the pattern of attempt 15: a placed RT|UAV texture with 4 mips
    // gets a per-mip SR->UAV transition and later an UNDEFINED->RENDER_TARGET activation with DISCARD:
    // (a) in the same list, (b) in a later list over a mixed published state, and (c) in a list
    // recorded before another list of the same batch changes one mip (per-subresource fix-up).
    private static void RunPartial(nint device)
    {
        const int width=64, Uav=3, RenderTargetLayout=2;
        const uint Compute=0x80, UavAccess=0x10, RenderTargetSync=0x40, RenderTargetAccess=8;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=1<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x84u};
            Guid iid=new Guid("6b3b2502-6e51-45b3-90ee-9884265e8df3");
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"CreateHeap parcial");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=4,Format=54,Samples=1,Flags=5u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,ShaderResource,0,0,0,&iid,&p),p,"CreatePlacedResource2 con 4 mips");
            iid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
            nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,0,&iid,&p),p,"Allocator parcial");
            nint allocator2=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,0,&iid,&p),p,"Allocator parcial 2");
            iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
            nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,0,allocator,0,&iid,&p),p,"Lista parcial");
            nint list2=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,0,allocator2,0,&iid,&p),p,"Lista parcial 2");
            iid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
            var queueDesc=new QueueDesc();
            nint queue=Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&queueDesc,&iid,&p),p,"Cola parcial");
            iid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
            nint fence=Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,"Cerca parcial");
            var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
            ulong value=0;
            void Mip(nint l,uint mip)
            {
                TextureBarrier* b=stackalloc TextureBarrier[1];
                b[0]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=Compute,AccessBefore=ShaderAccess,AccessAfter=UavAccess,
                    Before=ShaderResource,After=Uav,Resource=texture,Subresource=mip,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
                var g=new Group{Type=1,Count=1,Barriers=b};
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(l,80))(l,1,&g);
            }
            void Activate(nint l)
            {
                TextureBarrier* b=stackalloc TextureBarrier[2];
                b[0]=new TextureBarrier{SyncBefore=All,SyncAfter=RenderTargetSync,AccessBefore=NoAccess,AccessAfter=RenderTargetAccess,
                    Before=Undefined,After=RenderTargetLayout,Resource=texture,Subresource=uint.MaxValue,Flags=1};
                var g=new Group{Type=1,Count=1,Barriers=b};
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(l,80))(l,1,&g);
                b[1]=new TextureBarrier{SyncBefore=RenderTargetSync,SyncAfter=Pixel,AccessBefore=RenderTargetAccess,AccessAfter=ShaderAccess,
                    Before=RenderTargetLayout,After=ShaderResource,Resource=texture,Subresource=uint.MaxValue};
                var r=new Group{Type=1,Count=1,Barriers=b+1};
                ((delegate* unmanaged<nint,uint,Group*,void>)Slot(l,80))(l,1,&r);
            }
            void Close(nint l,string stage) => Check(((delegate* unmanaged<nint,int>)Slot(l,9))(l),stage);
            void Submit(nint* batch,uint n)
            {
                ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,n,batch);
                Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,++value),"Signal parcial");
                var timer=Stopwatch.StartNew();
                while (complete(fence)<value && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
                Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason parcial");
                if (complete(fence)!=value) throw new InvalidOperationException("Una lista de subrecursos no completó su cerca GPU.");
            }
            void Reset(nint l,nint a)
            {
                Check(((delegate* unmanaged<nint,int>)Slot(a,8))(a),"Reset del allocator parcial");
                Check(((delegate* unmanaged<nint,nint,nint,int>)Slot(l,10))(l,a,0),"Reset de la lista parcial");
            }
            // (a) mip 1 -> UAV, then activation of the whole texture in the same list.
            Mip(list,1);
            Activate(list);
            Close(list,"Close (a): activación tras transición de un mip en la misma lista");
            Submit(&list,1);
            // (b) mip 2 -> UAV published, then activation in a later list from mixed states.
            Reset(list,allocator);
            Mip(list,2);
            Close(list,"Close (b1): transición de un mip");
            Submit(&list,1);
            Reset(list,allocator);
            Activate(list);
            Close(list,"Close (b2): activación desde estados publicados mixtos");
            Submit(&list,1);
            // (c) list2 activates assuming the published state; list (first in the batch) moves mip 3 first.
            Reset(list,allocator);
            // list2 is still open from its creation: record into it directly.
            Activate(list2);
            Close(list2,"Close (c2): activación grabada antes del cambio de mip");
            Mip(list,3);
            Close(list,"Close (c1): transición de un mip en la primera lista del lote");
            nint* batch=stackalloc nint[2]{list,list2};
            Submit(batch,2);
            Console.WriteLine("PASS Vega: textura con 4 mips; transiciones por mip y activación UNDEFINED->RENDER_TARGET con DISCARD en la misma lista, desde estado publicado mixto y con corrección por subrecurso en el lote");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // ---- Rev 7l benches -------------------------------------------------------------------------
    [StructLayout(LayoutKind.Sequential)]
    private struct Footprint { public ulong Offset; public int Format; public uint Width, Height, Depth, RowPitch; }
    private static readonly Guid AllocatorIid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
    private static readonly Guid ListIid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
    private static readonly Guid QueueIid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
    private static readonly Guid FenceIid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
    private static readonly Guid HeapIid=new Guid("6b3b2502-6e51-45b3-90ee-9884265e8df3");
    private static readonly Guid DescriptorHeapIid=new Guid("8efb471d-616c-4f49-90f7-127bb763fa51");

    private static nint NewQueue(nint device,List<nint> objects,int type,string stage)
    {
        nint p=0; Guid iid=QueueIid;
        var desc=new QueueDesc{Type=type};
        return Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&desc,&iid,&p),p,stage);
    }
    private static nint NewFence(nint device,List<nint> objects,string stage)
    {
        nint p=0; Guid iid=FenceIid;
        return Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,stage);
    }
    private static (nint allocator,nint list) NewList(nint device,List<nint> objects,int type,string stage)
    {
        nint p=0; Guid iid=AllocatorIid;
        nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,type,&iid,&p),p,"Allocator "+stage);
        iid=ListIid;
        nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,type,allocator,0,&iid,&p),p,"Lista "+stage);
        return (allocator,list);
    }
    private static nint NewBuffer(nint device,List<nint> objects,int heapType,ulong bytes,uint state,string stage)
    {
        nint p=0; Guid iid=Resource;
        var props=new HeapProperties{Type=heapType,Creation=1,Visible=1};
        var desc=new ResourceDesc{Dimension=1,Width=bytes,Height=1,Arrays=1,Mips=1,Samples=1,Layout=1};
        return Keep(objects,((delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,uint,nint,Guid*,nint*,int>)Slot(device,27))
            (device,&props,0,&desc,state,0,&iid,&p),p,stage);
    }
    private static void Barriers(nint list,TextureBarrier* items,uint count)
    {
        var group=new Group{Type=1,Count=count,Barriers=items};
        ((delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80))(list,1,&group);
    }
    private static void CloseList(nint list,string stage) => Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),stage);
    private static void ResetList(nint list,nint allocator,string stage)
    {
        Check(((delegate* unmanaged<nint,int>)Slot(allocator,8))(allocator),"Reset del allocator: "+stage);
        Check(((delegate* unmanaged<nint,nint,nint,int>)Slot(list,10))(list,allocator,0),"Reset de la lista: "+stage);
    }
    private static void Execute(nint queue,nint list) => ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,1,&list);
    private static void Signal(nint queue,nint fence,ulong value,string stage) =>
        Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,value),"Signal: "+stage);
    private static void GpuWait(nint queue,nint fence,ulong value,string stage) =>
        Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,15))(queue,fence,value),"Wait: "+stage);
    private static void CpuWait(nint device,nint fence,ulong value,string stage)
    {
        var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
        var timer=Stopwatch.StartNew();
        while (complete(fence)<value && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
        Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason: "+stage);
        if (complete(fence)<value) throw new InvalidOperationException("La GPU no completó la cerca: "+stage);
    }
    private static void CopyTexture(nint list,nint dst,uint dstIndex,nint src,Footprint fp)
    {
        var to=new Location{Resource=dst,Type=0,Offset=dstIndex};
        var from=new Location{Resource=src,Type=1,Offset=fp.Offset,Format=fp.Format,Width=fp.Width,Height=fp.Height,Depth=fp.Depth,Pitch=fp.RowPitch};
        ((delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16))(list,&to,0,0,0,&from,0);
    }
    private static void CopyToBuffer(nint list,nint dst,Footprint fp,nint src,uint srcIndex)
    {
        var to=new Location{Resource=dst,Type=1,Offset=fp.Offset,Format=fp.Format,Width=fp.Width,Height=fp.Height,Depth=fp.Depth,Pitch=fp.RowPitch};
        var from=new Location{Resource=src,Type=0,Offset=srcIndex};
        ((delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16))(list,&to,0,0,0,&from,0);
    }
    private static byte StreamByte(ulong offset) => (byte)(offset*13+5);
    private static void CheckMips(nint buffer,Footprint* fp,uint* rows,ulong* rowBytes,int first,int count,string what)
    {
        byte* mapped=null;
        Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(buffer,8))(buffer,0,0,&mapped),"Map "+what);
        try {
            for (int m=first;m<first+count;m++)
                for (uint r=0;r<rows[m];r++)
                    for (ulong c=0;c<rowBytes[m];c++) {
                        ulong off=fp[m].Offset+r*fp[m].RowPitch+c;
                        if (mapped[off]!=StreamByte(off)) throw new InvalidOperationException($"{what}: mip {m}, fila {r}, byte {c} distinto");
                    }
        } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(buffer,9))(buffer,0,0); }
    }

    // Attempt 16: reserved BC7 texture with 9 mips created in SHADER_RESOURCE; the copy queue uploads
    // mips 1-8 with UNDEFINED->COMMON (SYNC_NONE, NO_ACCESS->COPY_DEST), the direct queue acquires it
    // (COMMON->SHADER_RESOURCE with SYNC_NONE) and reads it. Round 2 uploads mip 0 on the copy queue
    // (copy after copy, then read back on the same queue) while the direct queue reads mips 1-8.
    private static void RunStreaming(nint device)
    {
        const int Common=0;
        var objects=new List<nint>();
        try {
            nint p=0;
            Guid iid=Resource;
            var desc=new ResourceDesc{Dimension=3,Width=256,Height=256,Arrays=1,Mips=9,Format=98,Samples=1,Layout=2};
            nint texture=Keep(objects,((delegate* unmanaged<nint,ResourceDesc*,int,nint,nint,uint,nint,Guid*,nint*,int>)Slot(device,78))
                (device,&desc,ShaderResource,0,0,0,0,&iid,&p),p,"CreateReservedResource2 BC7 de streaming");
            var actual=new ResourceDesc();
            ((delegate* unmanaged<nint,ResourceDesc*,ResourceDesc*>)Slot(texture,10))(texture,&actual);
            Console.WriteLine($"INFO textura reservada BC7: flags=0x{actual.Flags:x} (0x20 = acceso simultáneo)");
            uint tiles=0;
            ((delegate* unmanaged<nint,nint,uint*,nint,nint,nint,uint,nint,void>)Slot(device,42))(device,texture,&tiles,0,0,0,0,0);
            if (tiles==0) throw new InvalidOperationException("GetResourceTiling no informó mosaicos.");
            var heapDesc=new HeapDesc{Size=tiles*65536UL,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x44u};
            iid=HeapIid;
            nint heap=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heapDesc,&iid,&p),p,"Heap de mosaicos");
            nint direct=NewQueue(device,objects,0,"Cola directa"), copyQueue=NewQueue(device,objects,3,"Cola de copia");
            nint fenceD=NewFence(device,objects,"Cerca directa"), fenceC=NewFence(device,objects,"Cerca de copia");
            uint* coord=stackalloc uint[4]{0,0,0,0};
            uint* size=stackalloc uint[4]{tiles,0,0,0};
            uint start=0, span=tiles;
            ((delegate* unmanaged<nint,nint,uint,uint*,uint*,nint,uint,uint*,uint*,uint*,uint,void>)Slot(direct,8))
                (direct,texture,1,coord,size,heap,1,null,&start,&span,0);
            Signal(direct,fenceD,1,"mosaicos");
            CpuWait(device,fenceD,1,"UpdateTileMappings");

            Footprint* fp=stackalloc Footprint[9];
            uint* rows=stackalloc uint[9];
            ulong* rowBytes=stackalloc ulong[9];
            ulong total=0;
            ((delegate* unmanaged<nint,ResourceDesc*,uint,uint,ulong,Footprint*,uint*,ulong*,ulong*,void>)Slot(device,38))
                (device,&desc,0,9,0,fp,rows,rowBytes,&total);
            nint upload=NewBuffer(device,objects,2,total,0xac3,"Subida BC7");
            byte* fill=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(upload,8))(upload,0,0,&fill),"Map subida BC7");
            for (ulong i=0;i<total;i++) fill[i]=StreamByte(i);
            ((delegate* unmanaged<nint,uint,nint,void>)Slot(upload,9))(upload,0,0);
            nint readA=NewBuffer(device,objects,3,total,0x400,"Lectura mips 1-8");
            nint readA2=NewBuffer(device,objects,3,total,0x400,"Lectura mips 1-8 (ronda 2)");
            nint readB=NewBuffer(device,objects,3,total,0x400,"Lectura mip 0 en cola de copia");
            nint readC=NewBuffer(device,objects,3,total,0x400,"Lectura mip 0 en cola directa");
            var (ca,cl)=NewList(device,objects,3,"de copia");
            var (da,dl)=NewList(device,objects,0,"directa");
            var (da2,dl2)=NewList(device,objects,0,"directa 2");
            TextureBarrier* t=stackalloc TextureBarrier[2];
            GlobalBarrier* g=stackalloc GlobalBarrier[1];

            // Round 1, copy queue: the exact barrier of attempt 16, eight mip uploads with a global
            // copy-to-copy dependency in the middle, and a release with SYNC_NONE.
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopyDestAccess,Before=Undefined,After=Common,
                Resource=texture,Subresource=1,Mips=8,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            for (uint m=1;m<=8;m++) {
                CopyTexture(cl,texture,m,upload,fp[m]);
                if (m==4) {
                    g[0]=new GlobalBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopyDestAccess};
                    var full=new Group{Type=0,Count=1,Barriers=(TextureBarrier*)g};
                    ((delegate* unmanaged<nint,uint,Group*,void>)Slot(cl,80))(cl,1,&full);
                }
            }
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopyDestAccess,AccessAfter=NoAccess,Before=Common,After=Common,
                Resource=texture,Subresource=1,Mips=8,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CloseList(cl,"Close de la subida por cola de copia (patrón del intento 16)");
            Execute(copyQueue,cl);
            Signal(copyQueue,fenceC,1,"subida mips 1-8");
            // Direct queue: acquire for sampling, then copy source (read to read), read back mips 1-8.
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Pixel,AccessBefore=NoAccess,AccessAfter=ShaderAccess,Before=Common,After=ShaderResource,
                Resource=texture,Subresource=uint.MaxValue};
            t[1]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=Copy,AccessBefore=ShaderAccess,AccessAfter=CopySourceAccess,Before=ShaderResource,
                After=CopySource,Resource=texture,Subresource=uint.MaxValue};
            Barriers(dl,t,2);
            for (uint m=1;m<=8;m++) CopyToBuffer(dl,readA,fp[m],texture,m);
            CloseList(dl,"Close de la lectura en cola directa");
            GpuWait(direct,fenceC,1,"directa espera la subida");
            Execute(direct,dl);
            Signal(direct,fenceD,2,"lectura mips 1-8");
            CpuWait(device,fenceD,2,"ronda 1");
            CheckMips(readA,fp,rows,rowBytes,1,8,"Streaming ronda 1");

            // Round 2: copy queue uploads mip 0 while the direct queue reads mips 1-8.
            ResetList(cl,ca,"copia ronda 2");
            ResetList(dl,da,"directa ronda 2");
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopyDestAccess,Before=Undefined,After=Common,
                Resource=texture,Subresource=0,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CopyTexture(cl,texture,0,upload,fp[0]);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopyDestAccess,Before=Common,After=Common,
                Resource=texture,Subresource=0,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CopyTexture(cl,texture,0,upload,fp[0]);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopySourceAccess,Before=Common,After=Common,
                Resource=texture,Subresource=0,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CopyToBuffer(cl,readB,fp[0],texture,0);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopySourceAccess,AccessAfter=NoAccess,Before=Common,After=Common,
                Resource=texture,Subresource=0,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CloseList(cl,"Close de la subida del mip 0 (copia, copia, lectura)");
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopySourceAccess,Before=Common,After=CopySource,
                Resource=texture,Subresource=1,Mips=8,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(dl,t,1);
            for (uint m=1;m<=8;m++) CopyToBuffer(dl,readA2,fp[m],texture,m);
            CloseList(dl,"Close de la lectura concurrente de mips 1-8");
            Execute(direct,dl);
            Execute(copyQueue,cl);
            Signal(copyQueue,fenceC,2,"subida mip 0");
            Signal(direct,fenceD,3,"lectura concurrente");
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopySourceAccess,Before=Common,After=CopySource,
                Resource=texture,Subresource=0,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(dl2,t,1);
            CopyToBuffer(dl2,readC,fp[0],texture,0);
            CloseList(dl2,"Close de la lectura del mip 0 en cola directa");
            GpuWait(direct,fenceC,2,"directa espera el mip 0");
            Execute(direct,dl2);
            Signal(direct,fenceD,4,"lectura mip 0");
            CpuWait(device,fenceD,4,"ronda 2");
            CpuWait(device,fenceC,2,"ronda 2 (copia)");
            CheckMips(readA2,fp,rows,rowBytes,1,8,"Streaming ronda 2, mips 1-8");
            CheckMips(readB,fp,rows,rowBytes,0,1,"Streaming ronda 2, mip 0 leído en la cola de copia");
            CheckMips(readC,fp,rows,rowBytes,0,1,"Streaming ronda 2, mip 0 leído en la cola directa");
            Console.WriteLine($"PASS Vega: textura reservada BC7 de streaming ({tiles} mosaicos): subida UNDEFINED->COMMON de mips 1-8 por cola de copia (intento 16), adquisición SYNC_NONE en la directa, mip 0 subido mientras se leen los demás, copia tras copia y lectura en la cola de copia; {total} bytes por ronda comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Rev 7m, attempt 17: placed BC4 2D array (no simultaneous access) created in COMMON. The copy queue
    // activates it with UNDEFINED->COMMON (SYNC_NONE, NO_ACCESS->COPY_DEST), uploads every subresource,
    // copies again over one (copy after copy in COMMON) and releases it with SYNC_NONE; the direct queue
    // acquires it (COMMON->SHADER_RESOURCE, SYNC_NONE), reads it back and returns it to COMMON. Round 2:
    // the copy queue acquires it again in COMMON (no activation), rewrites one mip, and the direct queue
    // reads it with COMMON->COPY_SOURCE.
    private static void RunPlacedCopy(nint device)
    {
        const int Common=0, Mips=4, Slices=2, Subs=Mips*Slices;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heapDesc=new HeapDesc{Size=4<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x44u};
            Guid iid=HeapIid;
            nint heap=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heapDesc,&iid,&p),p,"Heap de texturas");
            var desc=new ResourceDesc{Dimension=3,Width=64,Height=64,Arrays=Slices,Mips=Mips,Format=80,Samples=1,Flags=0u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,heap,0,&desc,Common,0,0,0,&iid,&p),p,"CreatePlacedResource2 BC4 en COMMON");
            nint direct=NewQueue(device,objects,0,"Cola directa"), copyQueue=NewQueue(device,objects,3,"Cola de copia");
            nint fenceD=NewFence(device,objects,"Cerca directa"), fenceC=NewFence(device,objects,"Cerca de copia");
            Footprint* fp=stackalloc Footprint[Subs];
            uint* rows=stackalloc uint[Subs];
            ulong* rowBytes=stackalloc ulong[Subs];
            ulong total=0;
            ((delegate* unmanaged<nint,ResourceDesc*,uint,uint,ulong,Footprint*,uint*,ulong*,ulong*,void>)Slot(device,38))
                (device,&desc,0,Subs,0,fp,rows,rowBytes,&total);
            nint upload=NewBuffer(device,objects,2,total,0xac3,"Subida BC4");
            byte* fill=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(upload,8))(upload,0,0,&fill),"Map subida BC4");
            for (ulong i=0;i<total;i++) fill[i]=StreamByte(i);
            ((delegate* unmanaged<nint,uint,nint,void>)Slot(upload,9))(upload,0,0);
            nint readA=NewBuffer(device,objects,3,total,0x400,"Lectura ronda 1");
            nint readB=NewBuffer(device,objects,3,total,0x400,"Lectura ronda 2");
            nint readC=NewBuffer(device,objects,3,total,0x400,"Lectura en cola de copia");
            var (ca,cl)=NewList(device,objects,3,"de copia");
            var (da,dl)=NewList(device,objects,0,"directa");
            TextureBarrier* t=stackalloc TextureBarrier[2];

            // Round 1, copy queue: the exact barrier of attempt 17 (whole resource).
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopyDestAccess,Before=Undefined,After=Common,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(cl,t,1);
            for (uint s=0;s<Subs;s++) CopyTexture(cl,texture,s,upload,fp[s]);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopyDestAccess,Before=Common,After=Common,
                Resource=texture,Subresource=1,Mips=1,Array=1,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CopyTexture(cl,texture,Mips+1,upload,fp[Mips+1]);
            // Read after write on the copy queue, still in COMMON.
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopySourceAccess,Before=Common,After=Common,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(cl,t,1);
            CopyToBuffer(cl,readC,fp[Mips+1],texture,Mips+1);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopySourceAccess,AccessAfter=NoAccess,Before=Common,After=Common,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(cl,t,1);
            CloseList(cl,"Close de la activación por cola de copia (patrón del intento 17)");
            Execute(copyQueue,cl);
            Signal(copyQueue,fenceC,1,"subida BC4");
            // Direct queue: acquire for sampling, read to copy source, read back, return to COMMON.
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Pixel,AccessBefore=NoAccess,AccessAfter=ShaderAccess,Before=Common,After=ShaderResource,
                Resource=texture,Subresource=uint.MaxValue};
            t[1]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=Copy,AccessBefore=ShaderAccess,AccessAfter=CopySourceAccess,Before=ShaderResource,
                After=CopySource,Resource=texture,Subresource=uint.MaxValue};
            Barriers(dl,t,2);
            for (uint s=0;s<Subs;s++) CopyToBuffer(dl,readA,fp[s],texture,s);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopySourceAccess,AccessAfter=NoAccess,Before=CopySource,After=Common,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(dl,t,1);
            CloseList(dl,"Close de la lectura en cola directa");
            GpuWait(direct,fenceC,1,"directa espera la subida");
            Execute(direct,dl);
            Signal(direct,fenceD,1,"lectura BC4");
            CpuWait(device,fenceD,1,"ronda 1");
            CheckMips(readA,fp,rows,rowBytes,0,Subs,"Textura colocada, ronda 1");
            CpuWait(device,fenceC,1,"copia ronda 1");
            CheckMips(readC,fp,rows,rowBytes,Mips+1,1,"Textura colocada, lectura tras escritura en la cola de copia");

            // Round 2: acquire in COMMON on the copy queue (no activation), rewrite mip 2 of slice 0.
            ResetList(cl,ca,"copia ronda 2");
            ResetList(dl,da,"directa ronda 2");
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopyDestAccess,Before=Common,After=Common,
                Resource=texture,Subresource=2,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CopyTexture(cl,texture,2,upload,fp[2]);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopyDestAccess,AccessAfter=NoAccess,Before=Common,After=Common,
                Resource=texture,Subresource=2,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(cl,t,1);
            CloseList(cl,"Close de la reescritura por cola de copia");
            t[0]=new TextureBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopySourceAccess,Before=Common,After=CopySource,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(dl,t,1);
            for (uint s=0;s<Subs;s++) CopyToBuffer(dl,readB,fp[s],texture,s);
            CloseList(dl,"Close de la segunda lectura");
            Execute(copyQueue,cl);
            Signal(copyQueue,fenceC,2,"reescritura");
            GpuWait(direct,fenceC,2,"directa espera la reescritura");
            Execute(direct,dl);
            Signal(direct,fenceD,2,"segunda lectura");
            CpuWait(device,fenceD,2,"ronda 2");
            CheckMips(readB,fp,rows,rowBytes,0,Subs,"Textura colocada, ronda 2");
            Console.WriteLine($"PASS Vega: textura colocada BC4 (4 mips, 2 capas) creada en COMMON: activación UNDEFINED->COMMON+COPY_DEST en cola de copia (intento 17), copia tras copia, lectura en la cola de copia, liberación y adquisición SYNC_NONE, retorno a COMMON y segunda subida; {total} bytes por ronda comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Rev 7n, attempt 18: placed R32_TYPELESS depth buffer created in DEPTH_STENCIL_WRITE, cleared, moved
    // to DIRECT_QUEUE_GENERIC_READ with DEPTH_STENCIL_READ|SHADER_RESOURCE (legacy DEPTH_READ plus both
    // shader-resource states), then to COPY_SOURCE and read back; a second list returns it to
    // DEPTH_STENCIL_WRITE from GENERIC_READ (published state), clears it again and reads it back.
    private static void RunDepthRead(nint device)
    {
        const int width=64, DepthWriteLayout=4, DirectGenericRead=19;
        const uint DepthSync=0x20, ReadSync=0x1020, DepthWriteAccess=0x20, DepthReadShader=0xC0;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=1<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x84u};
            Guid iid=HeapIid;
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"Heap de profundidad");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=1,Format=39,Samples=1,Flags=2u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,DepthWriteLayout,0,0,0,&iid,&p),p,"CreatePlacedResource2 R32_TYPELESS en DEPTH_STENCIL_WRITE");
            var viewHeap=stackalloc uint[4]{3,1,0,0};
            iid=DescriptorHeapIid;
            nint views=Keep(objects,((delegate* unmanaged<nint,uint*,Guid*,nint*,int>)Slot(device,14))(device,viewHeap,&iid,&p),p,"Heap de DSV");
            nint handle=0;
            ((delegate* unmanaged<nint,nint*,nint*>)Slot(views,9))(views,&handle);
            var dsv=stackalloc uint[6]{40,3,0,0,0,0};    // D32_FLOAT, TEXTURE2D, mip 0
            ((delegate* unmanaged<nint,nint,uint*,nint,void>)Slot(device,21))(device,texture,dsv,handle);
            nint direct=NewQueue(device,objects,0,"Cola directa");
            nint fence=NewFence(device,objects,"Cerca directa");
            Footprint fp; uint rows; ulong rowBytes, total;
            ((delegate* unmanaged<nint,ResourceDesc*,uint,uint,ulong,Footprint*,uint*,ulong*,ulong*,void>)Slot(device,38))
                (device,&desc,0,1,0,&fp,&rows,&rowBytes,&total);
            nint readA=NewBuffer(device,objects,3,total,0x400,"Lectura de profundidad 1");
            nint readB=NewBuffer(device,objects,3,total,0x400,"Lectura de profundidad 2");
            var (da,dl)=NewList(device,objects,0,"directa");
            TextureBarrier* t=stackalloc TextureBarrier[1];
            float[] values={0.375f,0.8125f};
            nint[] reads={readA,readB};
            for (int round=0;round<2;round++) {
                if (round==1) {
                    ResetList(dl,da,"profundidad ronda 2");
                    t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=DepthSync,AccessBefore=CopySourceAccess,AccessAfter=DepthReadShader,
                        Before=CopySource,After=DirectGenericRead,Resource=texture,Subresource=uint.MaxValue};
                    Barriers(dl,t,1);
                    t[0]=new TextureBarrier{SyncBefore=ReadSync,SyncAfter=DepthSync,AccessBefore=DepthReadShader,AccessAfter=DepthWriteAccess,
                        Before=DirectGenericRead,After=DepthWriteLayout,Resource=texture,Subresource=uint.MaxValue};
                    Barriers(dl,t,1);
                }
                ((delegate* unmanaged<nint,nint,uint,float,byte,uint,nint,void>)Slot(dl,47))(dl,handle,1,values[round],0,0,0);
                // The exact barrier of attempt 18.
                t[0]=new TextureBarrier{SyncBefore=DepthSync,SyncAfter=ReadSync,AccessBefore=DepthWriteAccess,AccessAfter=DepthReadShader,
                    Before=DepthWriteLayout,After=DirectGenericRead,Resource=texture,Subresource=uint.MaxValue};
                Barriers(dl,t,1);
                t[0]=new TextureBarrier{SyncBefore=ReadSync,SyncAfter=Copy,AccessBefore=DepthReadShader,AccessAfter=CopySourceAccess,
                    Before=DirectGenericRead,After=CopySource,Resource=texture,Subresource=uint.MaxValue};
                Barriers(dl,t,1);
                CopyToBuffer(dl,reads[round],fp,texture,0);
                CloseList(dl,$"Close de la lista de profundidad (ronda {round+1}, patrón del intento 18)");
                Execute(direct,dl);
                Signal(direct,fence,(ulong)round+1,"profundidad");
                CpuWait(device,fence,(ulong)round+1,"profundidad");
                byte* mapped=null;
                Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(reads[round],8))(reads[round],0,0,&mapped),"Map profundidad");
                try {
                    for (uint r=0;r<rows;r++) for (uint c=0;c<width;c++) {
                        float v=*(float*)(mapped+fp.Offset+r*fp.RowPitch+c*4);
                        if (v!=values[round]) throw new InvalidOperationException($"Profundidad ronda {round+1}: fila {r}, columna {c} = {v}");
                    }
                } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(reads[round],9))(reads[round],0,0); }
            }
            Console.WriteLine("PASS Vega: profundidad R32 colocada, DEPTH_STENCIL_WRITE->DIRECT_QUEUE_GENERIC_READ con DEPTH_STENCIL_READ|SHADER_RESOURCE (intento 18), lectura, regreso a DEPTH_STENCIL_WRITE desde el estado publicado y segunda limpieza; 2 x 4096 valores comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Activation of a placed UAV texture on the compute queue, UAV clear, UAV->UAV and UAV->SHADER_RESOURCE
    // on compute (legacy NON_PIXEL_SHADER_RESOURCE), then SHADER_RESOURCE->COPY_SOURCE on the direct
    // queue, whose declared SHADER_RESOURCE (pixel and non-pixel) is fixed up at the start of the batch.
    private static void RunComputeActivation(nint device)
    {
        const int width=64, pitch=256, Uav=3;
        const uint Compute=0x80, UavAccess=0x10;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=1<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x44u};
            Guid iid=HeapIid;
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"Heap de cómputo");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=1,Format=30,Samples=1,Flags=4u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,0,0,0,0,&iid,&p),p,"CreatePlacedResource2 UAV en COMMON");
            uint* visible=stackalloc uint[4]{0,1,1,0};
            uint* cpuOnly=stackalloc uint[4]{0,1,0,0};
            iid=DescriptorHeapIid;
            nint gpuHeap=Keep(objects,((delegate* unmanaged<nint,uint*,Guid*,nint*,int>)Slot(device,14))(device,visible,&iid,&p),p,"Heap de descriptores visible");
            nint cpuHeap=Keep(objects,((delegate* unmanaged<nint,uint*,Guid*,nint*,int>)Slot(device,14))(device,cpuOnly,&iid,&p),p,"Heap de descriptores de CPU");
            nint gpuCpuHandle=0, cpuHandle=0; ulong gpuHandle=0;
            ((delegate* unmanaged<nint,nint*,nint*>)Slot(gpuHeap,9))(gpuHeap,&gpuCpuHandle);
            ((delegate* unmanaged<nint,ulong*,ulong*>)Slot(gpuHeap,10))(gpuHeap,&gpuHandle);
            ((delegate* unmanaged<nint,nint*,nint*>)Slot(cpuHeap,9))(cpuHeap,&cpuHandle);
            ((delegate* unmanaged<nint,nint,nint,nint,nint,void>)Slot(device,19))(device,texture,0,0,gpuCpuHandle);
            ((delegate* unmanaged<nint,nint,nint,nint,nint,void>)Slot(device,19))(device,texture,0,0,cpuHandle);
            nint computeQueue=NewQueue(device,objects,2,"Cola de cómputo"), direct=NewQueue(device,objects,0,"Cola directa");
            nint fenceX=NewFence(device,objects,"Cerca de cómputo"), fenceD=NewFence(device,objects,"Cerca directa");
            var (xa,xl)=NewList(device,objects,2,"de cómputo");
            var (da,dl)=NewList(device,objects,0,"directa");
            ((delegate* unmanaged<nint,uint,nint*,void>)Slot(xl,28))(xl,1,&gpuHeap);
            TextureBarrier* t=stackalloc TextureBarrier[1];
            t[0]=new TextureBarrier{SyncBefore=All,SyncAfter=Compute,AccessBefore=NoAccess,AccessAfter=UavAccess,Before=Undefined,After=Uav,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(xl,t,1);
            uint* values=stackalloc uint[4]{0x11,0x22,0x33,0x44};
            ((delegate* unmanaged<nint,ulong,nint,nint,uint*,uint,nint,void>)Slot(xl,49))(xl,gpuHandle,cpuHandle,texture,values,0,0);
            t[0]=new TextureBarrier{SyncBefore=Compute,SyncAfter=Compute,AccessBefore=UavAccess,AccessAfter=UavAccess,Before=Uav,After=Uav,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(xl,t,1);
            t[0]=new TextureBarrier{SyncBefore=Compute,SyncAfter=Compute,AccessBefore=UavAccess,AccessAfter=ShaderAccess,Before=Uav,After=ShaderResource,
                Resource=texture,Subresource=uint.MaxValue};
            Barriers(xl,t,1);
            CloseList(xl,"Close de la activación en cola de cómputo");
            Execute(computeQueue,xl);
            Signal(computeQueue,fenceX,1,"cómputo");
            nint readback=NewBuffer(device,objects,3,(ulong)(pitch*width),0x400,"Lectura de cómputo");
            t[0]=new TextureBarrier{SyncBefore=Pixel,SyncAfter=Copy,AccessBefore=ShaderAccess,AccessAfter=CopySourceAccess,Before=ShaderResource,
                After=CopySource,Resource=texture,Subresource=uint.MaxValue};
            Barriers(dl,t,1);
            CopyToBuffer(dl,readback,new Footprint{Format=30,Width=width,Height=width,Depth=1,RowPitch=pitch},texture,0);
            CloseList(dl,"Close de la lectura en cola directa");
            GpuWait(direct,fenceX,1,"directa espera al cómputo");
            Execute(direct,dl);
            Signal(direct,fenceD,1,"lectura");
            CpuWait(device,fenceD,1,"activación en cómputo");
            byte* mapped=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(readback,8))(readback,0,0,&mapped),"Map lectura de cómputo");
            try {
                for (int row=0;row<width;row++) for (int px=0;px<width;px++)
                    for (int c=0;c<4;c++) if (mapped[row*pitch+px*4+c]!=(byte)(0x11*(c+1))) throw new InvalidOperationException("Cómputo: valor limpiado distinto");
            } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(readback,9))(readback,0,0); }
            Console.WriteLine("PASS Vega: activación UNDEFINED->UNORDERED_ACCESS en cola de cómputo, limpieza UAV, UAV->SR en cómputo y corrección al inicio del lote en la directa; 16384 bytes comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Activation of a single mip of a placed RT texture (UNDEFINED->RENDER_TARGET with DISCARD,
    // DiscardResource on that subresource only), clear of that mip and readback.
    private static void RunPartialActivation(nint device)
    {
        const int width=64, mip=1, mipWidth=32, pitch=256, RenderTargetLayout=2;
        const uint RenderTargetSync=0x40, RenderTargetAccess=8;
        var objects=new List<nint>();
        try {
            nint p=0;
            var heap=new HeapDesc{Size=1<<20,Props=new HeapProperties{Type=1,Creation=1,Visible=1},Flags=0x84u};
            Guid iid=HeapIid;
            nint memory=Keep(objects,((delegate* unmanaged<nint,HeapDesc*,Guid*,nint*,int>)Slot(device,28))(device,&heap,&iid,&p),p,"Heap RT parcial");
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=4,Format=28,Samples=1,Flags=1u};
            iid=Resource;
            nint texture=Keep(objects,((delegate* unmanaged<nint,nint,ulong,ResourceDesc*,int,nint,uint,nint,Guid*,nint*,int>)Slot(device,77))
                (device,memory,0,&desc,ShaderResource,0,0,0,&iid,&p),p,"CreatePlacedResource2 RT con 4 mips");
            uint* rtvHeap=stackalloc uint[4]{2,1,0,0};
            iid=DescriptorHeapIid;
            nint views=Keep(objects,((delegate* unmanaged<nint,uint*,Guid*,nint*,int>)Slot(device,14))(device,rtvHeap,&iid,&p),p,"Heap RTV");
            nint handle=0;
            ((delegate* unmanaged<nint,nint*,nint*>)Slot(views,9))(views,&handle);
            uint* rtv=stackalloc uint[6]{28,4,mip,0,0,0};
            ((delegate* unmanaged<nint,nint,uint*,nint,void>)Slot(device,20))(device,texture,rtv,handle);
            nint direct=NewQueue(device,objects,0,"Cola directa");
            nint fence=NewFence(device,objects,"Cerca");
            var (da,dl)=NewList(device,objects,0,"directa");
            TextureBarrier* t=stackalloc TextureBarrier[1];
            t[0]=new TextureBarrier{SyncBefore=All,SyncAfter=RenderTargetSync,AccessBefore=NoAccess,AccessAfter=RenderTargetAccess,Before=Undefined,
                After=RenderTargetLayout,Resource=texture,Subresource=mip,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1,Flags=1};
            Barriers(dl,t,1);
            float* color=stackalloc float[4]{0.25f,0.5f,0.75f,1f};
            ((delegate* unmanaged<nint,nint,float*,uint,nint,void>)Slot(dl,48))(dl,handle,color,0,0);
            t[0]=new TextureBarrier{SyncBefore=RenderTargetSync,SyncAfter=Copy,AccessBefore=RenderTargetAccess,AccessAfter=CopySourceAccess,
                Before=RenderTargetLayout,After=CopySource,Resource=texture,Subresource=mip,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(dl,t,1);
            nint readback=NewBuffer(device,objects,3,(ulong)(pitch*mipWidth),0x400,"Lectura del mip");
            CopyToBuffer(dl,readback,new Footprint{Format=28,Width=mipWidth,Height=mipWidth,Depth=1,RowPitch=pitch},texture,mip);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Pixel,AccessBefore=CopySourceAccess,AccessAfter=ShaderAccess,Before=CopySource,
                After=ShaderResource,Resource=texture,Subresource=mip,Mips=1,Array=0,Arrays=1,Plane=0,Planes=1};
            Barriers(dl,t,1);
            CloseList(dl,"Close de la activación de un mip");
            Execute(direct,dl);
            Signal(direct,fence,1,"activación parcial");
            CpuWait(device,fence,1,"activación parcial");
            byte* mapped=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(readback,8))(readback,0,0,&mapped),"Map del mip");
            try {
                byte* expected=stackalloc byte[4]{64,128,191,255};
                for (int row=0;row<mipWidth;row++) for (int px=0;px<mipWidth;px++) for (int c=0;c<4;c++)
                    if (Math.Abs(mapped[row*pitch+px*4+c]-expected[c])>1) throw new InvalidOperationException("Activación parcial: color distinto");
            } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(readback,9))(readback,0,0); }
            Console.WriteLine("PASS Vega: activación UNDEFINED->RENDER_TARGET con DISCARD de un solo mip (DiscardResource por región), limpieza y 4096 bytes comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    private static void ValidateDebugMessages(nint device)
    {
        Guid iid=new Guid("0742a90b-c387-483f-b946-30a7e4e61458");
        Check(Marshal.QueryInterface(device,in iid,out nint queue),"ID3D12InfoQueue");
        try {
            var count=((delegate* unmanaged<nint,ulong>)Slot(queue,8))(queue);
            var read=(delegate* unmanaged<nint,ulong,Message*,nuint*,int>)Slot(queue,5);
            bool errors=false;
            for (ulong i=0;i<count;i++) {
                nuint bytes=0;
                Check(read(queue,i,null,&bytes),"Tamaño del mensaje de depuración");
                var storage=Marshal.AllocHGlobal(checked((int)bytes));
                try {
                    var msg=(Message*)storage;
                    Check(read(queue,i,msg,&bytes),"Mensaje de depuración D3D12");
                    if(msg->Severity<=1) { errors=true; Console.Error.WriteLine(Marshal.PtrToStringAnsi(msg->Text)); }
                } finally { Marshal.FreeHGlobal(storage); }
            }
            if(errors) throw new InvalidOperationException("La capa de depuración informó corrupción o un error de Direct3D.");
            Console.WriteLine("PASS Vega: la capa de depuración no reportó errores ni corrupción");
        } finally { Marshal.Release(queue); }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct BufferBarrier { public uint SyncBefore, SyncAfter, AccessBefore, AccessAfter; public nint Resource; public ulong Offset, Size; }

    // Copy queue: two copies into the same buffer separated by COPY_DEST->COPY_DEST,
    // then COPY_DEST->COPY_SOURCE and a readback copy; data checked byte by byte.
    private static void RunCopyQueue(nint device,int type)
    {
        const int bytes=65536;
        var objects=new List<nint>();
        try {
            nint p=0;
            Guid iid=Resource;
            var desc=new ResourceDesc{Dimension=1,Width=bytes,Height=1,Arrays=1,Mips=1,Samples=1,Layout=1};
            var uploadProps=new HeapProperties{Type=2,Creation=1,Visible=1};
            var defaultProps=new HeapProperties{Type=1,Creation=1,Visible=1};
            var readProps=new HeapProperties{Type=3,Creation=1,Visible=1};
            var create=(delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,uint,nint,Guid*,nint*,int>)Slot(device,27);
            nint upload=Keep(objects,create(device,&uploadProps,0,&desc,0xac3,0,&iid,&p),p,"Búfer de subida");
            nint target=Keep(objects,create(device,&defaultProps,0,&desc,0,0,&iid,&p),p,"Búfer por defecto");
            nint readback=Keep(objects,create(device,&readProps,0,&desc,0x400,0,&iid,&p),p,"Búfer de lectura");
            byte* fill=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(upload,8))(upload,0,0,&fill),"Map upload");
            for(int i=0;i<bytes;i++) fill[i]=(byte)(i*31+7);
            ((delegate* unmanaged<nint,uint,nint,void>)Slot(upload,9))(upload,0,0);
            iid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
            nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,type,&iid,&p),p,"Allocator de copia");
            iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
            nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,type,allocator,0,&iid,&p),p,"Lista de copia");
            var copy=(delegate* unmanaged<nint,nint,ulong,nint,ulong,ulong,void>)Slot(list,15);
            var barrier=(delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80);
            BufferBarrier* b=stackalloc BufferBarrier[1];
            // Rev 7l: acquire with SYNC_NONE (buffer in COMMON at batch start, promoted by the copy).
            b[0]=new BufferBarrier{SyncBefore=0,SyncAfter=Copy,AccessBefore=NoAccess,AccessAfter=CopyDestAccess,Resource=target,Size=ulong.MaxValue};
            var acquire=new Group{ Type=2, Count=1, Barriers=(TextureBarrier*)b };
            barrier(list,1,&acquire);
            copy(list,target,0,upload,0,bytes/2);
            b[0]=new BufferBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopyDestAccess,Resource=target,Size=ulong.MaxValue};
            var group=new Group{ Type=2, Count=1, Barriers=(TextureBarrier*)b };
            barrier(list,1,&group);
            copy(list,target,bytes/2,upload,bytes/2,bytes/2);
            b[0]=new BufferBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopySourceAccess,Resource=target,Size=ulong.MaxValue};
            barrier(list,1,&group);
            copy(list,readback,0,target,0,bytes);
            // Rev 7l: release with SYNC_NONE (no later access in this batch; the buffer decays).
            b[0]=new BufferBarrier{SyncBefore=Copy,SyncAfter=0,AccessBefore=CopySourceAccess,AccessAfter=NoAccess,Resource=target,Size=ulong.MaxValue};
            barrier(list,1,&group);
            Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),"Close de la lista de copia");
            iid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
            var queueDesc=new QueueDesc{Type=type};
            nint queue=Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&queueDesc,&iid,&p),p,"Cola de copia");
            iid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
            nint fence=Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,"CreateFence");
            ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,1,&list);
            Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,1),"Signal de la cola de copia");
            var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
            var timer=Stopwatch.StartNew();
            while (complete(fence)<1 && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
            Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason (copia)");
            if (complete(fence)!=1) throw new InvalidOperationException("La cola de copia no completó su cerca.");
            byte* mapped=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(readback,8))(readback,0,0,&mapped),"Map readback (copia)");
            try {
                for(int i=0;i<bytes;i++) if(mapped[i]!=(byte)(i*31+7)) throw new InvalidOperationException("Cola de copia: datos distintos en el byte "+i);
            } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(readback,9))(readback,0,0); }
            Console.WriteLine($"PASS Vega: cola {(type==3?"de copia":type==2?"de cómputo":"directa")}, adquisición y liberación con SYNC_NONE, COPY_DEST->COPY_DEST entre dos copias de búfer y 65536 bytes comprobados");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    // Committed RT texture created with an explicit layout, then UNDEFINED->RENDER_TARGET with
    // DISCARD (Forza attempt 11), RT->COPY_DEST, pattern copy, COPY_SOURCE and readback check.
    private static void RunCommittedDiscard(nint device)
    {
        const int width=64, pitch=256, bytes=pitch*width;
        var objects=new List<nint>();
        try {
            nint p=0;
            Guid iid=Resource;
            var props=new HeapProperties{Type=1,Creation=1,Visible=1};
            var desc=new ResourceDesc{Dimension=3,Width=width,Height=width,Arrays=1,Mips=1,Format=26,Samples=1,Flags=1};
            nint texture=Keep(objects,((delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,int,nint,nint,uint,nint,Guid*,nint*,int>)Slot(device,76))
                (device,&props,0,&desc,ShaderResource,0,0,0,0,&iid,&p),p,"CreateCommittedResource3 RT");
            var buffer=new ResourceDesc{Dimension=1,Width=bytes,Height=1,Arrays=1,Mips=1,Samples=1,Layout=1};
            var uploadProps=new HeapProperties{Type=2,Creation=1,Visible=1};
            var readProps=new HeapProperties{Type=3,Creation=1,Visible=1};
            var create=(delegate* unmanaged<nint,HeapProperties*,uint,ResourceDesc*,uint,nint,Guid*,nint*,int>)Slot(device,27);
            nint upload=Keep(objects,create(device,&uploadProps,0,&buffer,0xac3,0,&iid,&p),p,"Subida RT");
            nint readback=Keep(objects,create(device,&readProps,0,&buffer,0x400,0,&iid,&p),p,"Lectura RT");
            byte* fill=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(upload,8))(upload,0,0,&fill),"Map upload RT");
            for(int row=0;row<width;row++) for(int offset=0;offset<pitch;offset++) fill[row*pitch+offset]=Pattern(row,offset);
            ((delegate* unmanaged<nint,uint,nint,void>)Slot(upload,9))(upload,0,0);
            iid=new Guid("6102dee4-af59-4b09-b999-b44d73f09b24");
            nint allocator=Keep(objects,((delegate* unmanaged<nint,int,Guid*,nint*,int>)Slot(device,9))(device,0,&iid,&p),p,"Allocator RT");
            iid=new Guid("dd171223-8b61-4769-90e3-160ccde4e2c1");
            nint list=Keep(objects,((delegate* unmanaged<nint,uint,int,nint,nint,Guid*,nint*,int>)Slot(device,12))(device,0,0,allocator,0,&iid,&p),p,"Lista RT");
            var barrier=(delegate* unmanaged<nint,uint,Group*,void>)Slot(list,80);
            var copy=(delegate* unmanaged<nint,Location*,uint,uint,uint,Location*,nint,void>)Slot(list,16);
            TextureBarrier* t=stackalloc TextureBarrier[1];
            var group=new Group{ Type=1, Count=1, Barriers=t };
            t[0]=new TextureBarrier{SyncBefore=All,SyncAfter=0x40,AccessBefore=NoAccess,AccessAfter=8,Before=Undefined,After=2,
                Resource=texture,Subresource=uint.MaxValue,Flags=1};
            barrier(list,1,&group);
            t[0]=new TextureBarrier{SyncBefore=0x40,SyncAfter=Copy,AccessBefore=8,AccessAfter=CopyDestAccess,Before=2,After=CopyDest,
                Resource=texture,Subresource=uint.MaxValue};
            barrier(list,1,&group);
            var src=new Location{Resource=upload,Type=1,Format=26,Width=width,Height=width,Depth=1,Pitch=pitch};
            var dst=new Location{Resource=texture};
            copy(list,&dst,0,0,0,&src,0);
            t[0]=new TextureBarrier{SyncBefore=Copy,SyncAfter=Copy,AccessBefore=CopyDestAccess,AccessAfter=CopySourceAccess,Before=CopyDest,After=CopySource,
                Resource=texture,Subresource=uint.MaxValue};
            barrier(list,1,&group);
            var to=new Location{Resource=readback,Type=1,Format=26,Width=width,Height=width,Depth=1,Pitch=pitch};
            copy(list,&to,0,0,0,&dst,0);
            Check(((delegate* unmanaged<nint,int>)Slot(list,9))(list),"Close lista RT");
            iid=new Guid("0ec870a6-5d7e-4c22-8cfc-5baae07616ed");
            var queueDesc=new QueueDesc();
            nint queue=Keep(objects,((delegate* unmanaged<nint,QueueDesc*,Guid*,nint*,int>)Slot(device,8))(device,&queueDesc,&iid,&p),p,"Cola RT");
            iid=new Guid("0a753dcf-c4d8-4b91-adf6-be5a60d95a76");
            nint fence=Keep(objects,((delegate* unmanaged<nint,ulong,uint,Guid*,nint*,int>)Slot(device,36))(device,0,0,&iid,&p),p,"Cerca RT");
            ((delegate* unmanaged<nint,uint,nint*,void>)Slot(queue,10))(queue,1,&list);
            Check(((delegate* unmanaged<nint,nint,ulong,int>)Slot(queue,14))(queue,fence,1),"Signal RT");
            var complete=(delegate* unmanaged<nint,ulong>)Slot(fence,8);
            var timer=Stopwatch.StartNew();
            while (complete(fence)<1 && timer.ElapsedMilliseconds<5000) Thread.Sleep(5);
            Check(((delegate* unmanaged<nint,int>)Slot(device,37))(device),"GetDeviceRemovedReason RT");
            if (complete(fence)!=1) throw new InvalidOperationException("La lista RT no completó su cerca.");
            byte* mapped=null;
            Check(((delegate* unmanaged<nint,uint,nint,byte**,int>)Slot(readback,8))(readback,0,0,&mapped),"Map readback RT");
            try {
                for(int row=0;row<width;row++) for(int offset=0;offset<width*4;offset++)
                    if(mapped[row*pitch+offset]!=Pattern(row,offset)) throw new InvalidOperationException("RT comprometida: patrón distinto");
            } finally { ((delegate* unmanaged<nint,uint,nint,void>)Slot(readback,9))(readback,0,0); }
            Console.WriteLine("PASS Vega: textura comprometida RT con layout inicial, UNDEFINED->RENDER_TARGET con DISCARD y patrón comprobado");
        } finally { for(int i=objects.Count-1;i>=0;i--) Marshal.Release(objects[i]); }
    }

    public static void Run(string proxyPath,string sdk)
    {
        Guid iid=new Guid("344488b7-6846-474b-b989-f027448245e0");
        nint debug=0, adapter=0, device=0, proxy=0;
        bool validateDebug=string.IsNullOrEmpty(sdk);
        if(validateDebug) Check(D3D12GetDebugInterface(&iid,&debug),"Capa de depuración de Microsoft");
        try {
            if(validateDebug) ((delegate* unmanaged<nint,void>)Slot(debug,3))(debug);
            adapter=OpenAdapter();
            proxy=NativeLibrary.Load(proxyPath);
            device=OpenDevice(proxy,adapter,sdk);
            // VEGA_ONLY=streaming|compute|partial|placed|depth runs a single rev 7l-7n bench (used to check an older DLL).
            string only=Environment.GetEnvironmentVariable("VEGA_ONLY") ?? "";
            try {
                if (only=="streaming") RunStreaming(device);
                else if (only=="compute") RunComputeActivation(device);
                else if (only=="partial") RunPartialActivation(device);
                else if (only=="placed") RunPlacedCopy(device);
                else if (only=="depth") RunDepthRead(device);
                else { RunAlias(device,false); RunAlias(device,false,false,true); RunAlias(device,true); RunAlias(device,false,true); RunAlias(device,false,true,true); RunAlias(device,true,true); RunCopyQueue(device,3); RunCopyQueue(device,2); RunCopyQueue(device,0); RunCommittedDiscard(device); RunMsaa(device,false); RunMsaa(device,true); RunPartial(device); RunStreaming(device); RunComputeActivation(device); RunPartialActivation(device); RunPlacedCopy(device); RunDepthRead(device); }
            }
            finally { if(validateDebug) ValidateDebugMessages(device); }
        } finally {
            if(device!=0) Marshal.Release(device);
            if(proxy!=0) NativeLibrary.Free(proxy);
            if(adapter!=0) Marshal.Release(adapter);
            if(debug!=0) Marshal.Release(debug);
        }
    }
}
