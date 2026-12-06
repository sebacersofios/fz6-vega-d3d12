#define CINTERFACE
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include "barriers.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace {

constexpr UINT width=4, height=4, row_pitch=256, payload=16;
constexpr UINT64 size=height*row_pitch;

template<class T> struct Release {
    void operator()(T* p) const { p->lpVtbl->Release(p); }
};
template<class T> using Com=std::unique_ptr<T,Release<T>>;

void check(bool condition,const char* item) {
    if (!condition) throw std::runtime_error(item);
}

void hr(HRESULT value,const char* item) {
    if (SUCCEEDED(value)) return;
    std::fprintf(stderr,"%s HRESULT=0x%08lx\n",item,static_cast<unsigned long>(value));
    throw std::runtime_error(item);
}

template<class T> Com<T> query(void* object,REFIID id) {
    auto* unknown=static_cast<IUnknown*>(object);
    T* result{};
    hr(unknown->lpVtbl->QueryInterface(unknown,id,reinterpret_cast<void**>(&result)),"QueryInterface");
    return Com<T>(result);
}

ID3D12Resource fake_texture{}, fake_buffer{};
bool fake_describe(ID3D12Resource* p,vega::Shape& out) {
    if (p==&fake_texture) {
        out={D3D12_RESOURCE_DIMENSION_TEXTURE2D,4,2,2,0};
        return true;
    }
    if (p==&fake_buffer) {
        out={D3D12_RESOURCE_DIMENSION_BUFFER,1,1,1,1024};
        return true;
    }
    return false;
}

D3D12_BUFFER_BARRIER buffer_copy(ID3D12Resource* p) {
    return {D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_COPY_DEST,
        D3D12_BARRIER_ACCESS_COPY_SOURCE,p,0,UINT64_MAX};
}

D3D12_TEXTURE_BARRIER texture_copy(ID3D12Resource* p) {
    D3D12_TEXTURE_BARRIER b{};
    b.SyncBefore=b.SyncAfter=D3D12_BARRIER_SYNC_COPY;
    b.AccessBefore=D3D12_BARRIER_ACCESS_COPY_DEST;
    b.AccessAfter=D3D12_BARRIER_ACCESS_COPY_SOURCE;
    b.LayoutBefore=D3D12_BARRIER_LAYOUT_COPY_DEST;
    b.LayoutAfter=D3D12_BARRIER_LAYOUT_COPY_SOURCE;
    b.pResource=p;
    return b;
}

void cpu_tests() {
    constexpr auto direct=D3D12_COMMAND_LIST_TYPE_DIRECT;
    auto text=texture_copy(&fake_texture);
    text.Subresources={1,2,1,1,1,1};
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_TEXTURE;
    group.NumBarriers=1;
    group.pTextureBarriers=&text;
    auto result=vega::translate({&group,1},direct,fake_describe);
    check(!result.error && result.barriers.size()==2 &&
          result.barriers[0].Transition.Subresource==13 && result.barriers[1].Transition.Subresource==14,
          "texture range calculates mip, array and plane");
    text.Subresources.NumMipLevels=UINT_MAX;
    result=vega::translate({&group,1},direct,fake_describe);
    check(result.error && result.barriers.empty(),"invalid mip range rejected");
    text.Subresources={UINT_MAX,0,0,0,0,0};
    result=vega::translate({&group,1},direct,fake_describe);
    check(!result.error && result.barriers.size()==1 &&
          result.barriers[0].Transition.Subresource==D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
          "explicit all-subresources sentinel");
    text.Flags=D3D12_TEXTURE_BARRIER_FLAG_DISCARD;
    check(vega::translate({&group,1},direct,fake_describe).error,"discard rejected");

    auto buffer=buffer_copy(&fake_buffer);
    group.Type=D3D12_BARRIER_TYPE_BUFFER;
    group.pBufferBarriers=&buffer;
    result=vega::translate({&group,1},direct,fake_describe);
    check(!result.error && result.barriers.size()==1 &&
        result.barriers[0].Transition.StateBefore==D3D12_RESOURCE_STATE_COPY_DEST &&
        result.barriers[0].Transition.StateAfter==D3D12_RESOURCE_STATE_COPY_SOURCE,"buffer copy ordering");
    buffer.Offset=32;
    check(vega::translate({&group,1},direct,fake_describe).error,"partial buffer must fail");
    buffer.Offset=0;
    buffer.SyncBefore=D3D12_BARRIER_SYNC_SPLIT;
    check(vega::translate({&group,1},direct,fake_describe).error,"split barrier must fail");
    buffer=buffer_copy(&fake_buffer);
    D3D12_GLOBAL_BARRIER uav{D3D12_BARRIER_SYNC_COMPUTE_SHADING,D3D12_BARRIER_SYNC_COMPUTE_SHADING,
          D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS};
    D3D12_BARRIER_GROUP global{};
    global.Type=D3D12_BARRIER_TYPE_GLOBAL;
    global.NumBarriers=1;
    global.pGlobalBarriers=&uav;
    result=vega::translate({&global,1},direct,fake_describe);
    check(!result.error && result.barriers.size()==1 && result.barriers[0].Type==D3D12_RESOURCE_BARRIER_TYPE_UAV &&
          result.barriers[0].UAV.pResource==nullptr,"global UAV barrier preserved");
    uav={D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_COPY_DEST,D3D12_BARRIER_ACCESS_COPY_SOURCE};
    const D3D12_BARRIER_GROUP batch[]={group,global};
    result=vega::translate(batch,direct,fake_describe);
    check(result.error && result.group==1 && result.barriers.empty(),"unsupported global dependency rejects the whole batch");
    std::puts("PASS CPU: range, all-subresources, explicit buffer states, UAV, split, discard, partial and atomic failure");
}

Com<IDXGIAdapter1> vega_adapter() {
    IDXGIFactory1* raw{};
    hr(CreateDXGIFactory1(IID_IDXGIFactory1,reinterpret_cast<void**>(&raw)),"CreateDXGIFactory1");
    Com<IDXGIFactory1> factory(raw);
    for (UINT i=0;;++i) {
        IDXGIAdapter1* selected{};
        auto status=factory->lpVtbl->EnumAdapters1(factory.get(),i,&selected);
        if (status==DXGI_ERROR_NOT_FOUND) break;
        hr(status,"EnumAdapters1");
        Com<IDXGIAdapter1> adapter(selected);
        DXGI_ADAPTER_DESC1 dxgi{};
        hr(adapter->lpVtbl->GetDesc1(adapter.get(),&dxgi),"GetDesc1");
        if (dxgi.VendorId==0x1002 && dxgi.DeviceId==0x1638 && !(dxgi.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)) {
            std::printf("Vega %04x:%04x dedicated=%llu shared=%llu\n",dxgi.VendorId,dxgi.DeviceId,
                static_cast<unsigned long long>(dxgi.DedicatedVideoMemory),static_cast<unsigned long long>(dxgi.SharedSystemMemory));
            return adapter;
        }
    }
    throw std::runtime_error("Vega 1002:1638 not found");
}

Com<ID3D12Device10> create(HMODULE module,IDXGIAdapter1* adapter,const char* core) {
    auto find=reinterpret_cast<decltype(&D3D12GetInterface)>(GetProcAddress(module,"D3D12GetInterface"));
    check(find!=nullptr,"D3D12GetInterface export");
    ID3D12SDKConfiguration1* config_raw{};
    hr(find(CLSID_D3D12SDKConfiguration,IID_ID3D12SDKConfiguration1,reinterpret_cast<void**>(&config_raw)),
        "get SDK configuration");
    Com<ID3D12SDKConfiguration1> config(config_raw);
    ID3D12DeviceFactory* factory_raw{};
    hr(config->lpVtbl->CreateDeviceFactory(config.get(),619,core,IID_ID3D12DeviceFactory,reinterpret_cast<void**>(&factory_raw)),
        "game SDK factory");
    Com<ID3D12DeviceFactory> factory(factory_raw);
    ID3D12Device10* device{};
    hr(factory->lpVtbl->CreateDevice(factory.get(),reinterpret_cast<IUnknown*>(adapter),D3D_FEATURE_LEVEL_12_1,
       IID_ID3D12Device10,reinterpret_cast<void**>(&device)), "DeviceFactory::CreateDevice");
    return Com<ID3D12Device10>(device);
}

std::array<UINT,5> features(ID3D12Device10* d) {
    D3D12_FEATURE_DATA_SHADER_MODEL shader{D3D_SHADER_MODEL_6_7};
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options12{};
    const D3D_FEATURE_LEVEL levels_requested[]={D3D_FEATURE_LEVEL_12_2,D3D_FEATURE_LEVEL_12_1,D3D_FEATURE_LEVEL_12_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS levels{UINT(std::size(levels_requested)),levels_requested,{}};
    auto check_feature=d->lpVtbl->CheckFeatureSupport;
    hr(check_feature(d,D3D12_FEATURE_FEATURE_LEVELS,&levels,sizeof(levels)),"feature level");
    hr(check_feature(d,D3D12_FEATURE_SHADER_MODEL,&shader,sizeof(shader)),"shader model");
    hr(check_feature(d,D3D12_FEATURE_D3D12_OPTIONS7,&options7,sizeof(options7)),"options 7");
    hr(check_feature(d,D3D12_FEATURE_D3D12_OPTIONS12,&options12,sizeof(options12)),"options 12");
    return {UINT(levels.MaxSupportedFeatureLevel),UINT(shader.HighestShaderModel),UINT(options7.MeshShaderTier),
        UINT(options7.SamplerFeedbackTier),UINT(options12.EnhancedBarriersSupported)};
}

Com<ID3D12Resource> resource(ID3D12Device10* d,D3D12_HEAP_TYPE type,D3D12_RESOURCE_DIMENSION dim,
                            D3D12_BARRIER_LAYOUT layout,UINT64 buffer_size=size) {
    D3D12_HEAP_PROPERTIES hp{type,D3D12_CPU_PAGE_PROPERTY_UNKNOWN,D3D12_MEMORY_POOL_UNKNOWN,1,1};
    D3D12_RESOURCE_DESC1 desc{};
    desc.Dimension=dim;
    desc.Width=dim==D3D12_RESOURCE_DIMENSION_BUFFER ? buffer_size : width;
    desc.Height=dim==D3D12_RESOURCE_DIMENSION_BUFFER ? 1 : height;
    desc.DepthOrArraySize=1;
    desc.MipLevels=1;
    desc.Format=dim==D3D12_RESOURCE_DIMENSION_BUFFER ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count=1;
    desc.Layout=dim==D3D12_RESOURCE_DIMENSION_BUFFER ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN;
    ID3D12Resource* raw{};
    hr(d->lpVtbl->CreateCommittedResource3(d,&hp,D3D12_HEAP_FLAG_NONE,&desc,layout,nullptr,nullptr,0,nullptr,
        IID_ID3D12Resource,reinterpret_cast<void**>(&raw)), "CreateCommittedResource3");
    return Com<ID3D12Resource>(raw);
}

Com<ID3D12CommandQueue> queue(ID3D12Device10* d) {
    const D3D12_COMMAND_QUEUE_DESC desc{};
    ID3D12CommandQueue* result{};
    hr(d->lpVtbl->CreateCommandQueue(d,&desc,IID_ID3D12CommandQueue,reinterpret_cast<void**>(&result)),"CreateCommandQueue");
    return Com<ID3D12CommandQueue>(result);
}

void gpu_tests(ID3D12Device10* d) {
    constexpr auto buffer=D3D12_RESOURCE_DIMENSION_BUFFER;
    constexpr auto undefined=D3D12_BARRIER_LAYOUT_UNDEFINED;
    auto upload=resource(d,D3D12_HEAP_TYPE_UPLOAD,buffer,undefined);
    auto scratch=resource(d,D3D12_HEAP_TYPE_DEFAULT,buffer,undefined);
    auto from_buffer=resource(d,D3D12_HEAP_TYPE_READBACK,buffer,undefined);
    auto from_texture=resource(d,D3D12_HEAP_TYPE_READBACK,buffer,undefined);
    auto texture=resource(d,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_DIMENSION_TEXTURE2D,D3D12_BARRIER_LAYOUT_COPY_DEST);
    std::array<unsigned char,size> source{};
    for (UINT y=0;y<height;++y)
        for (UINT x=0;x<payload;++x) source[y*row_pitch+x]=static_cast<unsigned char>(y*31+x*7+1);
    const D3D12_RANGE none{}, all{0,source.size()};
    void* mapped{};
    hr(upload->lpVtbl->Map(upload.get(),0,&none,&mapped),"Map upload");
    std::memcpy(mapped,source.data(),source.size());
    upload->lpVtbl->Unmap(upload.get(),0,&all);

    ID3D12CommandAllocator* alloc_raw{};
    auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr(d->lpVtbl->CreateCommandAllocator(d,type,IID_ID3D12CommandAllocator,reinterpret_cast<void**>(&alloc_raw)),
        "CreateCommandAllocator");
    Com<ID3D12CommandAllocator> allocator(alloc_raw);
    ID3D12GraphicsCommandList7* list_raw{};
    hr(d->lpVtbl->CreateCommandList1(d,0,type,D3D12_COMMAND_LIST_FLAG_NONE,IID_ID3D12GraphicsCommandList7,
        reinterpret_cast<void**>(&list_raw)), "CreateCommandList1");
    Com<ID3D12GraphicsCommandList7> list(list_raw);
    auto q=queue(d);
    ID3D12Fence* fence_raw{};
    hr(d->lpVtbl->CreateFence(d,0,D3D12_FENCE_FLAG_NONE,IID_ID3D12Fence,reinterpret_cast<void**>(&fence_raw)),"CreateFence");
    Com<ID3D12Fence> fence(fence_raw);
    hr(list->lpVtbl->Reset(list.get(),allocator.get(),nullptr),"initial Reset");
    list->lpVtbl->CopyBufferRegion(list.get(),scratch.get(),0,upload.get(),0,payload);

    D3D12_TEXTURE_COPY_LOCATION tex{};
    tex.pResource=texture.get();
    tex.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const D3D12_SUBRESOURCE_FOOTPRINT footprint{DXGI_FORMAT_R8G8B8A8_UNORM,width,height,1,row_pitch};
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource=upload.get();
    src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint=footprint;
    list->lpVtbl->CopyTextureRegion(list.get(),&tex,0,0,0,&src,nullptr);

    auto b=buffer_copy(scratch.get());
    auto t=texture_copy(texture.get());
    D3D12_BARRIER_GROUP barriers[2]{};
    barriers[0].Type=D3D12_BARRIER_TYPE_BUFFER;
    barriers[0].NumBarriers=1;
    barriers[0].pBufferBarriers=&b;
    barriers[1].Type=D3D12_BARRIER_TYPE_TEXTURE;
    barriers[1].NumBarriers=1;
    barriers[1].pTextureBarriers=&t;
    list->lpVtbl->Barrier(list.get(),2,barriers);
    list->lpVtbl->CopyBufferRegion(list.get(),from_buffer.get(),0,scratch.get(),0,payload);
    D3D12_TEXTURE_COPY_LOCATION dst=src;
    dst.pResource=from_texture.get();
    list->lpVtbl->CopyTextureRegion(list.get(),&dst,0,0,0,&tex,nullptr);
    hr(list->lpVtbl->Close(list.get()),"Close translated batch");
    auto* submitted=reinterpret_cast<ID3D12CommandList*>(list.get());
    q->lpVtbl->ExecuteCommandLists(q.get(),1,&submitted);
    hr(q->lpVtbl->Signal(q.get(),fence.get(),1),"Signal good queue");
    const ULONGLONG start=GetTickCount64();
    while (fence->lpVtbl->GetCompletedValue(fence.get())<1 && GetTickCount64()-start<5000) Sleep(5);
    check(fence->lpVtbl->GetCompletedValue(fence.get())==1,"translated GPU command list completed normally");
    const D3D12_RANGE small{0,payload};
    hr(from_buffer->lpVtbl->Map(from_buffer.get(),0,&small,&mapped),"Map buffer readback");
    check(std::memcmp(source.data(),mapped,payload)==0,"buffer readback matched");
    from_buffer->lpVtbl->Unmap(from_buffer.get(),0,&none);
    hr(from_texture->lpVtbl->Map(from_texture.get(),0,&all,&mapped),"Map texture readback");
    for (UINT y=0;y<height;++y)
        check(std::memcmp(source.data()+y*row_pitch,static_cast<unsigned char*>(mapped)+y*row_pitch,payload)==0,
            "texture readback matched");
    from_texture->lpVtbl->Unmap(from_texture.get(),0,&none);
    std::puts("PASS Vega GPU: translated buffer and texture copies, fence completed, 16 buffer bytes and 64 texture bytes verified");

    auto bad_queue=queue(d);
    hr(allocator->lpVtbl->Reset(allocator.get()),"allocator Reset after completed submit");
    hr(list->lpVtbl->Reset(list.get(),allocator.get(),nullptr),"Reset for negative test");
    D3D12_GLOBAL_BARRIER bad{D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,
        D3D12_BARRIER_ACCESS_COPY_DEST,D3D12_BARRIER_ACCESS_COPY_SOURCE};
    D3D12_BARRIER_GROUP global{};
    global.Type=D3D12_BARRIER_TYPE_GLOBAL;
    global.NumBarriers=1;
    global.pGlobalBarriers=&bad;
    list->lpVtbl->Barrier(list.get(),1,&global);
    check(list->lpVtbl->Close(list.get())==E_NOTIMPL,"unsupported global barrier rejected at Close");
    bad_queue->lpVtbl->ExecuteCommandLists(bad_queue.get(),1,&submitted);
    check(bad_queue->lpVtbl->Signal(bad_queue.get(),fence.get(),2)==E_NOTIMPL,
        "invalid submission cannot signal completion");
    hr(allocator->lpVtbl->Reset(allocator.get()),"allocator Reset after rejected submit");
    hr(list->lpVtbl->Reset(list.get(),allocator.get(),nullptr),"Reset cleared rejection");
    hr(list->lpVtbl->Close(list.get()),"Close after Reset");
    q->lpVtbl->ExecuteCommandLists(q.get(),1,&submitted);
    hr(q->lpVtbl->Signal(q.get(),fence.get(),2),"Signal unaffected queue");
    const ULONGLONG check_start=GetTickCount64();
    while (fence->lpVtbl->GetCompletedValue(fence.get())<2 && GetTickCount64()-check_start<5000) Sleep(5);
    check(fence->lpVtbl->GetCompletedValue(fence.get())==2,"recovered list submitted normally");
    hr(d->lpVtbl->GetDeviceRemovedReason(d),"device removal status");
    std::puts("PASS Vega GPU: unsupported dependency rejected, queue refused it, Reset recovered the list");
}

void alias_test(ID3D12Device10* d,bool tiled,bool initialize=false) {
    constexpr UINT tile_bytes=D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=128;
    desc.DepthOrArraySize=desc.MipLevels=1;
    desc.Format=initialize ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE;
    D3D12_HEAP_DESC heap_desc{};
    heap_desc.SizeInBytes=tile_bytes;
    heap_desc.Properties={D3D12_HEAP_TYPE_DEFAULT,D3D12_CPU_PAGE_PROPERTY_UNKNOWN,D3D12_MEMORY_POOL_UNKNOWN,1,1};
    heap_desc.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    ID3D12Heap* raw_heap{};
    hr(d->lpVtbl->CreateHeap(d,&heap_desc,IID_ID3D12Heap,reinterpret_cast<void**>(&raw_heap)),"CreateHeap for alias testing");
    Com<ID3D12Heap> heap(raw_heap);

    auto create_alias=[&] {
        ID3D12Resource* raw{};
        if (tiled) {
            hr(d->lpVtbl->CreateReservedResource2(d,&desc,D3D12_BARRIER_LAYOUT_COPY_DEST,nullptr,nullptr,0,nullptr,
                IID_ID3D12Resource,reinterpret_cast<void**>(&raw)),"CreateReservedResource2 tiled texture");
        } else {
            D3D12_RESOURCE_DESC1 placed{};
            placed.Dimension=desc.Dimension;
            placed.Width=desc.Width;
            placed.Height=desc.Height;
            placed.DepthOrArraySize=desc.DepthOrArraySize;
            placed.MipLevels=desc.MipLevels;
            placed.Format=desc.Format;
            placed.SampleDesc=desc.SampleDesc;
            placed.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
            if (initialize) placed.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            const auto layout=initialize ? D3D12_BARRIER_LAYOUT_SHADER_RESOURCE : D3D12_BARRIER_LAYOUT_COPY_DEST;
            hr(d->lpVtbl->CreatePlacedResource2(d,heap.get(),0,&placed,layout,nullptr,0,nullptr,
                IID_ID3D12Resource,reinterpret_cast<void**>(&raw)),"CreatePlacedResource2 overlapping texture");
        }
        return Com<ID3D12Resource>(raw);
    };
    auto first=create_alias(), second=create_alias();

    constexpr auto buffer=D3D12_RESOURCE_DIMENSION_BUFFER;
    constexpr auto undefined=D3D12_BARRIER_LAYOUT_UNDEFINED;
    auto upload=resource(d,D3D12_HEAP_TYPE_UPLOAD,buffer,undefined,2*tile_bytes);
    auto readback=resource(d,D3D12_HEAP_TYPE_READBACK,buffer,undefined,2*tile_bytes);
    std::array<unsigned char,2*tile_bytes> data{};
    for (UINT i=0;i<data.size();++i) data[i]=static_cast<unsigned char>(i*17+(i/tile_bytes)*97+(i>>8));
    const D3D12_RANGE none{}, all{0,data.size()};
    void* mapped{};
    hr(upload->lpVtbl->Map(upload.get(),0,&none,&mapped),"Map tiled upload");
    std::memcpy(mapped,data.data(),data.size());
    upload->lpVtbl->Unmap(upload.get(),0,&all);

    auto q=queue(d);
    const D3D12_TILED_RESOURCE_COORDINATE origin{};
    const D3D12_TILE_REGION_SIZE region{1,FALSE,0,0,0};
    if (tiled) {
        UINT tiles{}, subresources=1;
        D3D12_PACKED_MIP_INFO packed{};
        D3D12_TILE_SHAPE shape{};
        D3D12_SUBRESOURCE_TILING tiling{};
        d->lpVtbl->GetResourceTiling(d,first.get(),&tiles,&packed,&shape,&subresources,0,&tiling);
        check(tiles==1 && subresources==1 && packed.NumPackedMips==0 &&
            shape.WidthInTexels==128 && shape.HeightInTexels==128,"single standard 64 KiB tile");
        const D3D12_TILE_RANGE_FLAGS range_flag=D3D12_TILE_RANGE_FLAG_NONE;
        const UINT offset=0, count=1;
        q->lpVtbl->UpdateTileMappings(q.get(),first.get(),1,&origin,&region,heap.get(),1,&range_flag,&offset,&count,D3D12_TILE_MAPPING_FLAG_NONE);
        q->lpVtbl->CopyTileMappings(q.get(),second.get(),&origin,first.get(),&origin,&region,D3D12_TILE_MAPPING_FLAG_NONE);
    }

    constexpr auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandAllocator* raw_allocator{};
    hr(d->lpVtbl->CreateCommandAllocator(d,type,IID_ID3D12CommandAllocator,reinterpret_cast<void**>(&raw_allocator)),"Create tiled allocator");
    Com<ID3D12CommandAllocator> allocator(raw_allocator);
    ID3D12GraphicsCommandList7* raw_list{};
    hr(d->lpVtbl->CreateCommandList(d,0,type,allocator.get(),nullptr,IID_ID3D12GraphicsCommandList7,
        reinterpret_cast<void**>(&raw_list)),"Create tiled command list");
    Com<ID3D12GraphicsCommandList7> list(raw_list);
    auto copy_and_read=[&](ID3D12Resource* before,ID3D12Resource* selected,UINT64 start) {
        const bool alias_discard=initialize && before;
        if (!alias_discard) {
            D3D12_RESOURCE_BARRIER alias{};
            alias.Type=D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
            alias.Aliasing={before,selected};
            list->lpVtbl->ResourceBarrier(list.get(),1,&alias);
        }
        D3D12_TEXTURE_COPY_LOCATION texture{};
        texture.pResource=selected;
        texture.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION linear{};
        linear.pResource=upload.get();
        linear.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        linear.PlacedFootprint={start,{desc.Format,128,128,1,512}};
        auto transition=texture_copy(selected);
        D3D12_BARRIER_GROUP group{};
        group.Type=D3D12_BARRIER_TYPE_TEXTURE;
        group.NumBarriers=1;
        group.pTextureBarriers=&transition;
        if (alias_discard) {
            transition.SyncBefore=D3D12_BARRIER_SYNC_ALL;
            transition.SyncAfter=D3D12_BARRIER_SYNC_PIXEL_SHADING;
            transition.LayoutBefore=D3D12_BARRIER_LAYOUT_UNDEFINED;
            transition.LayoutAfter=D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;
            transition.AccessBefore=D3D12_BARRIER_ACCESS_NO_ACCESS;
            transition.AccessAfter=D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
            transition.Flags=D3D12_TEXTURE_BARRIER_FLAG_DISCARD;
            transition.Subresources.IndexOrFirstMipLevel=UINT32_MAX;
            const auto activation=transition;
            list->lpVtbl->Barrier(list.get(),1,&group);
            transition.SyncBefore=D3D12_BARRIER_SYNC_PIXEL_SHADING;
            transition.SyncAfter=D3D12_BARRIER_SYNC_NONE;
            transition.LayoutBefore=activation.LayoutAfter;
            transition.LayoutAfter=activation.LayoutBefore;
            transition.AccessBefore=activation.AccessAfter;
            transition.AccessAfter=activation.AccessBefore;
            transition.Flags=D3D12_TEXTURE_BARRIER_FLAG_NONE;
            list->lpVtbl->Barrier(list.get(),1,&group);
            transition=activation;
            list->lpVtbl->Barrier(list.get(),1,&group);
            transition=texture_copy(selected);
            transition.SyncBefore=D3D12_BARRIER_SYNC_PIXEL_SHADING;
            transition.LayoutBefore=D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;
            transition.AccessBefore=D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
        } else if (tiled) {
            list->lpVtbl->CopyTiles(list.get(),selected,&origin,&region,upload.get(),start,D3D12_TILE_COPY_FLAG_LINEAR_BUFFER_TO_SWIZZLED_TILED_RESOURCE);
        } else {
            if (initialize) {
                D3D12_RESOURCE_BARRIER write{};
                write.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                write.Transition={selected,UINT32_MAX,vega::alias_read_state,D3D12_RESOURCE_STATE_COPY_DEST};
                list->lpVtbl->ResourceBarrier(list.get(),1,&write);
            }
            list->lpVtbl->CopyTextureRegion(list.get(),&texture,0,0,0,&linear,nullptr);
        }
        list->lpVtbl->Barrier(list.get(),1,&group);
        linear.pResource=readback.get();
        if (tiled)
            list->lpVtbl->CopyTiles(list.get(),selected,&origin,&region,readback.get(),start,D3D12_TILE_COPY_FLAG_SWIZZLED_TILED_RESOURCE_TO_LINEAR_BUFFER);
        else
            list->lpVtbl->CopyTextureRegion(list.get(),&linear,0,0,0,&texture,nullptr);
    };
    copy_and_read(nullptr,first.get(),0);
    copy_and_read(first.get(),second.get(),tile_bytes);
    hr(list->lpVtbl->Close(list.get()),"Close tiled alias list");
    ID3D12Fence* raw_fence{};
    hr(d->lpVtbl->CreateFence(d,0,D3D12_FENCE_FLAG_NONE,IID_ID3D12Fence,reinterpret_cast<void**>(&raw_fence)),"Create tiled fence");
    Com<ID3D12Fence> fence(raw_fence);
    auto* submitted=reinterpret_cast<ID3D12CommandList*>(list.get());
    q->lpVtbl->ExecuteCommandLists(q.get(),1,&submitted);
    hr(q->lpVtbl->Signal(q.get(),fence.get(),1),"Signal tiled alias list");
    const ULONGLONG start=GetTickCount64();
    while (fence->lpVtbl->GetCompletedValue(fence.get())<1 && GetTickCount64()-start<5000) Sleep(5);
    check(fence->lpVtbl->GetCompletedValue(fence.get())==1,"tiled alias GPU fence completed");
    hr(d->lpVtbl->GetDeviceRemovedReason(d),"tiled alias device status");
    hr(readback->lpVtbl->Map(readback.get(),0,&all,&mapped),"Map tiled alias readback");
    if (initialize) std::fill(data.begin()+tile_bytes,data.end(),0);
    const bool matches=std::memcmp(mapped,data.data(),data.size())==0;
    readback->lpVtbl->Unmap(readback.get(),0,&none);
    check(matches,"both tile readbacks match after switching aliases");
    std::puts(initialize ? "PASS Vega GPU: discard, alias deactivation and reactivation initialized the replacement texture" :
        tiled ? "PASS Vega GPU: CreateReservedResource2, tile mapping and alias switch, 128 KiB readback verified" :
        "PASS Vega GPU: CreatePlacedResource2, overlapping heap alias switch, 128 KiB readback verified");
}

void depth_alias_test(ID3D12Device10* d) {
    D3D12_HEAP_DESC heap_desc{};
    heap_desc.SizeInBytes=1u<<20;
    heap_desc.Properties={D3D12_HEAP_TYPE_DEFAULT,D3D12_CPU_PAGE_PROPERTY_UNKNOWN,D3D12_MEMORY_POOL_UNKNOWN,1,1};
    heap_desc.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
    ID3D12Heap* raw_heap{};
    hr(d->lpVtbl->CreateHeap(d,&heap_desc,IID_ID3D12Heap,reinterpret_cast<void**>(&raw_heap)),"Create depth alias heap");
    Com<ID3D12Heap> heap(raw_heap);
    D3D12_RESOURCE_DESC1 desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=64;
    desc.MipLevels=desc.DepthOrArraySize=1;
    desc.Format=DXGI_FORMAT_R32G8X24_TYPELESS;
    desc.SampleDesc.Count=1;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    constexpr auto read=D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;
    constexpr auto undefined=D3D12_BARRIER_LAYOUT_UNDEFINED;
    ID3D12Resource* raw_texture{};
    hr(d->lpVtbl->CreatePlacedResource2(d,heap.get(),0,&desc,read,nullptr,0,nullptr,
        IID_ID3D12Resource,reinterpret_cast<void**>(&raw_texture)),"Create placed depth alias");
    Com<ID3D12Resource> texture(raw_texture);

    constexpr auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandAllocator* raw_allocator{};
    hr(d->lpVtbl->CreateCommandAllocator(d,type,IID_ID3D12CommandAllocator,reinterpret_cast<void**>(&raw_allocator)),"Create depth allocator");
    Com<ID3D12CommandAllocator> allocator(raw_allocator);
    ID3D12GraphicsCommandList7* raw_list{};
    hr(d->lpVtbl->CreateCommandList(d,0,type,allocator.get(),nullptr,IID_ID3D12GraphicsCommandList7,
        reinterpret_cast<void**>(&raw_list)),"Create depth alias list");
    Com<ID3D12GraphicsCommandList7> list(raw_list);
    auto begin=texture_copy(texture.get());
    begin.SyncBefore=D3D12_BARRIER_SYNC_ALL;
    begin.SyncAfter=D3D12_BARRIER_SYNC_PIXEL_SHADING;
    begin.AccessBefore=D3D12_BARRIER_ACCESS_NO_ACCESS;
    begin.AccessAfter=D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
    begin.LayoutBefore=undefined;
    begin.LayoutAfter=read;
    begin.Flags=D3D12_TEXTURE_BARRIER_FLAG_DISCARD;
    begin.Subresources.IndexOrFirstMipLevel=UINT32_MAX;
    auto end=begin;
    end.SyncBefore=begin.SyncAfter;
    end.SyncAfter=D3D12_BARRIER_SYNC_NONE;
    end.AccessBefore=begin.AccessAfter;
    end.AccessAfter=begin.AccessBefore;
    end.LayoutBefore=read;
    end.LayoutAfter=undefined;
    end.Flags=D3D12_TEXTURE_BARRIER_FLAG_NONE;
    const D3D12_TEXTURE_BARRIER sequence[]={begin,end,begin};
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_TEXTURE;
    group.NumBarriers=UINT(std::size(sequence));
    group.pTextureBarriers=sequence;
    list->lpVtbl->Barrier(list.get(),1,&group);
    hr(list->lpVtbl->Close(list.get()),"Close depth alias list");
    auto q=queue(d);
    ID3D12Fence* raw_fence{};
    hr(d->lpVtbl->CreateFence(d,0,D3D12_FENCE_FLAG_NONE,IID_ID3D12Fence,reinterpret_cast<void**>(&raw_fence)),"Create depth fence");
    Com<ID3D12Fence> fence(raw_fence);
    auto* submitted=reinterpret_cast<ID3D12CommandList*>(list.get());
    q->lpVtbl->ExecuteCommandLists(q.get(),1,&submitted);
    hr(q->lpVtbl->Signal(q.get(),fence.get(),1),"Signal depth alias");
    const auto time=GetTickCount64();
    while (fence->lpVtbl->GetCompletedValue(fence.get())<1 && GetTickCount64()-time<5000) Sleep(5);
    check(fence->lpVtbl->GetCompletedValue(fence.get())==1,"depth-discard fence completed");
    hr(d->lpVtbl->GetDeviceRemovedReason(d),"depth-discard device status");
    std::puts("PASS Vega GPU: depth/stencil discard and reactivation completed in one barrier batch");
}

} // namespace

static int run_probe(const char* dll,const char* sdk) {
    try {
        cpu_tests();
        if (!dll) return 0;
        auto adapter=vega_adapter();
        HMODULE native=LoadLibraryExA("d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        check(native!=nullptr,"native system D3D12");
        const auto baseline=features(create(native,adapter.get(),sdk).get());
        HMODULE proxy=LoadLibraryExA(dll,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        check(proxy!=nullptr && proxy!=native,"load experimental proxy by absolute path");
        auto device=create(proxy,adapter.get(),sdk);
        const auto current=features(device.get());
        check(current==baseline && current[0]==0xc100 && current[1]==0x67 && current[2]==0 && current[4]==0,
            "proxy must preserve native feature level, SM, mesh, sampler and enhanced flags");
        std::printf("PASS native features FL=%04x SM=%02x mesh=%u sampler=%u enhanced=%u\n",
             current[0],current[1],current[2],current[3],current[4]);
        gpu_tests(device.get());
        alias_test(device.get(),true);
        alias_test(device.get(),false);
        alias_test(device.get(),false,true);
        depth_alias_test(device.get());
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr,"FAIL: %s\n",error.what());
        return 1;
    }
}

#ifdef VEGA_PROBE_LIBRARY
extern "C" __declspec(dllexport) int VegaProbe(const char* dll,const char* sdk) {
    const auto result=run_probe(dll,sdk);
    std::fflush(stdout);
    std::fflush(stderr);
    return result;
}
#else
int main(int argc,char** argv) {
    if (argc==2 && std::strcmp(argv[1],"--cpu")==0) return run_probe(nullptr,nullptr);
    if (argc==3) return run_probe(argv[1],argv[2]);
    std::fputs("usage: vega-probe <absolute proxy dll> <Agility SDK directory with trailing backslash>\n",stderr);
    return 1;
}
#endif
