// D3D12 Enhanced Barriers to legacy barriers translator for AMD Vega (see README.md and NOTICE.md).
#define CINTERFACE
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include "barriers.hpp"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <array>
#include <set>
#include <vector>

namespace {

constexpr GUID marker_device = {0x29fa3914,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID marker_list   = {0x29fa3915,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID marker_error  = {0x29fa3916,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID marker_queue  = {0x29fa3917,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID marker_closed = {0x29fa3918,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID alias_state_key = {0x29fa3919,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID marker_committed = {0x29fa391a,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
// Marks every texture whose legacy state is tracked (placed or committed).
constexpr GUID marker_alias_placed ={0x29fa391b,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID alias_list_key = {0x29fa391c,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
// Rev 7l: simultaneous-access texture whose legacy state decays to COMMON after every submission.
constexpr GUID marker_decaying = {0x29fa391d,0xe4cf,0x4ad7,{0xbc,0x1f,0x8c,0x3e,0x10,0x2a,0x4f,0x99}};
constexpr GUID clsid_device_factory = {0x114863bf,0xc386,0x4aee,{0xb3,0x9d,0x8f,0x0b,0xbb,0x06,0x29,0x55}};
std::atomic_uint feature_calls{}, barrier_calls{}, resource_calls{}, submission_calls{};

void log(const char* format, ...) noexcept {
    static std::mutex lock;
    std::lock_guard guard(lock);
    static FILE* file = []() -> FILE* {
        wchar_t path[MAX_PATH]{};
        DWORD size=GetTempPathW(MAX_PATH,path);
        if (!size || size>=MAX_PATH-36) return nullptr;
        _snwprintf(path+size,MAX_PATH-size,L"fz6-vega-%lu.log",GetCurrentProcessId());
        return _wfopen(path,L"ab");
    }();
    if (!file) return;
    std::fprintf(file,"%llu tid=%lu ",static_cast<unsigned long long>(GetTickCount64()),GetCurrentThreadId());
    va_list args;
    va_start(args, format);
    std::vfprintf(file,format,args);
    va_end(args);
    std::fputc('\n',file);
    std::fflush(file);
}

// Rev 7o: diagnostic level. Normal (default): start-up, warnings, failures and rejections only.
// Detailed (the 7n behavior): every trace, the barrier pattern inventory and the resource creation
// notes. Enabled by a file "fz6-vega-diagnostico.txt" next to this DLL or FZ6_VEGA_DIAGNOSTICO=1.
bool detailed_log() noexcept {
    static const bool value=[] {
        wchar_t flag[4]{};
        if (GetEnvironmentVariableW(L"FZ6_VEGA_DIAGNOSTICO",flag,4)==1 && flag[0]==L'1') return true;
        HMODULE self{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&detailed_log),&self)) return false;
        wchar_t path[MAX_PATH]{};
        const DWORD size=GetModuleFileNameW(self,path,MAX_PATH);
        if (!size || size>=MAX_PATH) return false;
        wchar_t* slash=wcsrchr(path,L'\\');
        const wchar_t name[]=L"\\fz6-vega-diagnostico.txt";
        if (!slash || size_t(slash-path)+std::size(name)>=MAX_PATH) return false;
        std::copy(std::begin(name),std::end(name),slash);
        return GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES;
    }();
    return value;
}


HMODULE original_module() noexcept {
    static HMODULE module=[] {
        wchar_t path[MAX_PATH]{};
        UINT size=GetSystemDirectoryW(path,MAX_PATH);
        if (!size || size>=MAX_PATH-12) return HMODULE{};
        const wchar_t suffix[]=L"\\d3d12.dll";
        std::copy(std::begin(suffix),std::end(suffix),path+size);
        return LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return module;
}

template<typename T>
T system_proc(const char* name) noexcept {
    HMODULE module=original_module();
    return module ? reinterpret_cast<T>(GetProcAddress(module,name)) : nullptr;
}

template<typename T>
HRESULT qi(void* object, REFIID iid, T** out) {
    auto* unknown=static_cast<IUnknown*>(object);
    return unknown->lpVtbl->QueryInterface(unknown,iid,reinterpret_cast<void**>(out));
}

template<typename T>
void release(T* object) {
    if (object) object->lpVtbl->Release(object);
}

template<class T> using ComPtr=std::unique_ptr<T,decltype(&release<T>)>;

bool supported_list(D3D12_COMMAND_LIST_TYPE type) {
    return type==D3D12_COMMAND_LIST_TYPE_DIRECT || type==D3D12_COMMAND_LIST_TYPE_COMPUTE ||
        type==D3D12_COMMAND_LIST_TYPE_COPY;
}

bool marked(void* object, REFGUID key) {
    auto* d3d=static_cast<ID3D12Object*>(object);
    UINT size=sizeof(UINT);
    UINT value{};
    return SUCCEEDED(d3d->lpVtbl->GetPrivateData(d3d,key,&size,&value)) && size==sizeof(value) && value!=0;
}

bool mark(void* object, REFGUID key, bool value=true) {
    auto* d3d=static_cast<ID3D12Object*>(object);
    UINT on=1;
    return SUCCEEDED(d3d->lpVtbl->SetPrivateData(d3d,key,value ? sizeof(on) : 0,value ? &on : nullptr));
}

void reject_submission(void* object) {
    if (mark(object,marker_error)) return;
    log("could not store the rejection marker; aborting instead of submitting invalid work");
    RaiseException(ERROR_INVALID_DATA,EXCEPTION_NONCONTINUABLE,0,nullptr);
}

struct Slot { size_t index; void* hook; };
struct Original { void* address; void* hook; };
std::mutex patch_lock;
std::map<std::pair<void**,size_t>,Original> original_slots;

template<typename T>
void** vtable(T* object) {
    return *reinterpret_cast<void***>(object);
}

template<typename T, typename Object>
T original(Object* object, size_t index) {
    std::lock_guard guard(patch_lock);
    auto found=original_slots.find({vtable(object),index});
    return found==original_slots.end() ? nullptr : reinterpret_cast<T>(found->second.address);
}

bool replace_entry(void** address, void* replacement) {
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(address,&memory,sizeof(memory)) || memory.State!=MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    DWORD old{};
    constexpr DWORD execute = PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY;
    if (!VirtualProtect(address,sizeof(void*),(memory.Protect & execute) ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE,&old))
        return false;
    void* before=InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(address),replacement);
    DWORD ignored{};
    if (VirtualProtect(address,sizeof(void*),old,&ignored)) return true;
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(address),before);
    VirtualProtect(address,sizeof(void*),old,&ignored);
    return false;
}

bool patch(void* object, std::initializer_list<Slot> slots) noexcept {
    if (!object) return false;
    try {
        std::lock_guard guard(patch_lock);
        // Once a COM object retains one of our function pointers, keep the DLL
        // alive until process exit even if the caller releases its DLL handle.
        static const bool pinned=[] {
            HMODULE self{};
            return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&patch),&self)!=FALSE;
        }();
        if (!pinned) return false;
        void** table=vtable(object);
        std::vector<Slot> pending;
        pending.reserve(slots.size());
        for (const auto& s : slots) {
            auto [it, inserted]=original_slots.try_emplace({table,s.index},Original{table[s.index],s.hook});
            (void)inserted;
            if (!it->second.address || it->second.hook!=s.hook || it->second.address==s.hook) return false;
            if (table[s.index]==s.hook) continue;
            if (table[s.index]!=it->second.address) return false;
            pending.push_back(s);
        }
        size_t applied=0;
        for (;applied<pending.size();++applied) {
            const auto& s=pending[applied];
            if (replace_entry(&table[s.index],s.hook)) continue;
            while (applied) {
                const auto& undo=pending[--applied];
                if (!replace_entry(&table[undo.index],original_slots.at({table,undo.index}).address))
                    log("rollback failed slot=%zu; affected object remains fail-closed",undo.index);
            }
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

#define SLOT(interface_name, method) (offsetof(interface_name##Vtbl,method)/sizeof(void*))
#define HOOK(interface_name, method, name) {SLOT(interface_name,method),reinterpret_cast<void*>(&name)}
#define ORIGINAL(interface_name, method, object) original<decltype(interface_name##Vtbl::method)>(object,SLOT(interface_name,method))

bool vega_adapter(ID3D12Device* device, bool report_memory) {
    LUID id{};
    device->lpVtbl->GetAdapterLuid(device,&id);
    IDXGIFactory4* factory{};
    if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory4,reinterpret_cast<void**>(&factory)))) return false;
    IDXGIAdapter1* adapter{};
    const HRESULT found=factory->lpVtbl->EnumAdapterByLuid(factory,id,IID_IDXGIAdapter1,reinterpret_cast<void**>(&adapter));
    release(factory);
    if (FAILED(found) || !adapter) return false;
    DXGI_ADAPTER_DESC1 desc{};
    const bool match=SUCCEEDED(adapter->lpVtbl->GetDesc1(adapter,&desc)) &&
        desc.VendorId==0x1002 && desc.DeviceId==0x1638 && (desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)==0;
    if (match && report_memory) {
        log("adapter %04x:%04x dedicated=%llu shared=%llu",desc.VendorId,desc.DeviceId,
            static_cast<unsigned long long>(desc.DedicatedVideoMemory),static_cast<unsigned long long>(desc.SharedSystemMemory));
        IDXGIAdapter3* adapter3{};
        if (SUCCEEDED(qi(adapter,IID_IDXGIAdapter3,&adapter3))) {
            for (auto segment : {DXGI_MEMORY_SEGMENT_GROUP_LOCAL,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL}) {
                DXGI_QUERY_VIDEO_MEMORY_INFO mem{};
                HRESULT hr=adapter3->lpVtbl->QueryVideoMemoryInfo(adapter3,0,segment,&mem);
                log("native DXGI memory segment=%d hr=%08lx budget=%llu usage=%llu available=%llu reserved=%llu",
                    int(segment),static_cast<unsigned long>(hr),static_cast<unsigned long long>(mem.Budget),
                    static_cast<unsigned long long>(mem.CurrentUsage),static_cast<unsigned long long>(mem.AvailableForReservation),
                    static_cast<unsigned long long>(mem.CurrentReservation));
            }
            release(adapter3);
        }
    }
    release(adapter);
    return match;
}

bool describe_resource(ID3D12Resource* resource, vega::Shape& shape) {
    D3D12_RESOURCE_DESC desc{};
    resource->lpVtbl->GetDesc(resource,&desc);
    shape={desc.Dimension,desc.MipLevels,desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : desc.DepthOrArraySize,1,desc.Width};
    shape.placed_alias=marked(resource,marker_alias_placed);
    shape.depth_alias=(desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)!=0;
    shape.render_target=(desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)!=0;
    shape.committed=shape.placed_alias && marked(resource,marker_committed);
    if (desc.Dimension==D3D12_RESOURCE_DIMENSION_BUFFER) return true;
    shape.decaying=marked(resource,marker_decaying);
    if ((desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && !shape.decaying) return false;
    ID3D12Device* owner{};
    if (FAILED(resource->lpVtbl->GetDevice(resource,IID_ID3D12Device,reinterpret_cast<void**>(&owner)))) return false;
    D3D12_FEATURE_DATA_FORMAT_INFO format{desc.Format,0};
    HRESULT hr=owner->lpVtbl->CheckFeatureSupport(owner,D3D12_FEATURE_FORMAT_INFO,&format,sizeof(format));
    release(owner);
    shape.planes=format.PlaneCount;
    return SUCCEEDED(hr) && shape.planes!=0;
}

HRESULT STDMETHODCALLTYPE checked_features(ID3D12Device* device,D3D12_FEATURE feature,void* data,UINT size) {
    auto fn=ORIGINAL(ID3D12Device,CheckFeatureSupport,device);
    if (!fn) return E_UNEXPECTED;
    const bool trace=feature_calls.fetch_add(1)<96;
    if (trace && detailed_log()) log("CheckFeatureSupport begin feature=%u bytes=%u",unsigned(feature),size);
    HRESULT hr=fn(device,feature,data,size);
    if ((trace && detailed_log()) || FAILED(hr)) log("CheckFeatureSupport end feature=%u hr=%08lx",unsigned(feature),static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && data) {
        if (feature==D3D12_FEATURE_SHADER_MODEL && size>=sizeof(D3D12_FEATURE_DATA_SHADER_MODEL))
            log("native shader-model=0x%x",unsigned(static_cast<D3D12_FEATURE_DATA_SHADER_MODEL*>(data)->HighestShaderModel));
        if (feature==D3D12_FEATURE_D3D12_OPTIONS7 && size>=sizeof(D3D12_FEATURE_DATA_D3D12_OPTIONS7)) {
            const auto& options=*static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS7*>(data);
            log("native mesh=%u sampler=%u",unsigned(options.MeshShaderTier),unsigned(options.SamplerFeedbackTier));
        }
        if (feature==D3D12_FEATURE_D3D12_OPTIONS12 && size>=sizeof(D3D12_FEATURE_DATA_D3D12_OPTIONS12)) {
            const auto& options=*static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS12*>(data);
            log("native enhanced=%d culled=%d relaxed=%d (feature result unchanged)",
                options.EnhancedBarriersSupported,int(options.MSPrimitivesPipelineStatisticIncludesCulledPrimitives),
                options.RelaxedFormatCastingSupported);
        }
    }
    return hr;
}

bool initial_state(const D3D12_RESOURCE_DESC1& desc, D3D12_HEAP_TYPE heap, D3D12_BARRIER_LAYOUT layout, vega::State& state) {
    if (desc.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER)
        return heap==D3D12_HEAP_TYPE_DEFAULT && vega::layout_state(layout,D3D12_COMMAND_LIST_TYPE_DIRECT,state);
    if (layout!=D3D12_BARRIER_LAYOUT_UNDEFINED) return false;
    switch (heap) {
        case D3D12_HEAP_TYPE_DEFAULT: state=D3D12_RESOURCE_STATE_COMMON; return true;
        case D3D12_HEAP_TYPE_UPLOAD: state=D3D12_RESOURCE_STATE_GENERIC_READ; return true;
        case D3D12_HEAP_TYPE_READBACK: state=D3D12_RESOURCE_STATE_COPY_DEST; return true;
        default: return false;
    }
}

// Published legacy state of a tracked texture, per subresource (rev 7k). One entry means
// every subresource has that state; otherwise there is one entry per subresource, indexed
// like D3D12 subresources (mip + slice*mips + plane*mips*slices).
struct AliasResourceState {
    ID3D12CommandQueue* queue{};
    std::vector<vega::State> states;
    bool known{};
    AliasResourceState()=default;
    AliasResourceState(ID3D12CommandQueue* q,vega::State s,bool k) : queue(q), states{s}, known(k) {}
};

struct AliasStateHeader {
    ID3D12CommandQueue* queue;
    UINT count;
    UINT known;
};

bool load_alias_state(ID3D12Resource* resource,AliasResourceState& state) {
    UINT size=0;
    if (FAILED(resource->lpVtbl->GetPrivateData(resource,alias_state_key,&size,nullptr)) || size<sizeof(AliasStateHeader))
        return false;
    std::vector<unsigned char> blob(size);
    if (FAILED(resource->lpVtbl->GetPrivateData(resource,alias_state_key,&size,blob.data())) || size!=blob.size()) return false;
    AliasStateHeader header{};
    std::memcpy(&header,blob.data(),sizeof(header));
    if (!header.count || size!=sizeof(header)+size_t(header.count)*sizeof(vega::State)) return false;
    state.queue=header.queue;
    state.known=header.known!=0;
    state.states.resize(header.count);
    std::memcpy(state.states.data(),blob.data()+sizeof(header),size_t(header.count)*sizeof(vega::State));
    return true;
}

bool save_alias_state(ID3D12Resource* resource,const AliasResourceState& state) {
    if (state.states.empty()) return false;
    const bool uniform=std::all_of(state.states.begin(),state.states.end(),[&](vega::State s) { return s==state.states.front(); });
    const UINT count=uniform ? 1u : UINT(state.states.size());
    std::vector<unsigned char> blob(sizeof(AliasStateHeader)+size_t(count)*sizeof(vega::State));
    const AliasStateHeader header{state.queue,count,state.known?1u:0u};
    std::memcpy(blob.data(),&header,sizeof(header));
    std::memcpy(blob.data()+sizeof(header),state.states.data(),size_t(count)*sizeof(vega::State));
    return SUCCEEDED(resource->lpVtbl->SetPrivateData(resource,alias_state_key,UINT(blob.size()),blob.data()));
}

// Number of D3D12 subresources (mips x slices x planes); 0 if it cannot be determined.
UINT subresource_count(ID3D12Resource* resource) {
    D3D12_RESOURCE_DESC desc{};
    resource->lpVtbl->GetDesc(resource,&desc);
    if (desc.Dimension==D3D12_RESOURCE_DIMENSION_BUFFER) return 1;
    const UINT slices=desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : desc.DepthOrArraySize;
    static std::mutex lock;
    static std::map<DXGI_FORMAT,UINT> planes;
    UINT plane_count=0;
    {
        const std::lock_guard guard(lock);
        if (auto it=planes.find(desc.Format); it!=planes.end()) plane_count=it->second;
    }
    if (!plane_count) {
        ID3D12Device* owner{};
        if (FAILED(resource->lpVtbl->GetDevice(resource,IID_ID3D12Device,reinterpret_cast<void**>(&owner))) || !owner) return 0;
        D3D12_FEATURE_DATA_FORMAT_INFO info{desc.Format,0};
        const HRESULT hr=owner->lpVtbl->CheckFeatureSupport(owner,D3D12_FEATURE_FORMAT_INFO,&info,sizeof(info));
        release(owner);
        if (FAILED(hr) || !info.PlaneCount) return 0;
        plane_count=info.PlaneCount;
        const std::lock_guard guard(lock);
        planes[desc.Format]=plane_count;
    }
    return UINT(desc.MipLevels)*slices*plane_count;
}

// Published states expanded to one entry per subresource; empty on a size mismatch.
std::vector<vega::State> expanded(const AliasResourceState& state,UINT count) {
    if (state.states.size()==1) return std::vector<vega::State>(count,state.states.front());
    if (state.states.size()==count) return state.states;
    return {};
}

// Diagnostic registry (rev 7i). Every 2D texture that passes through a creation hook is
// recorded by pointer, so a rejected barrier can report where its resource came from,
// which tracking conditions applied and whether the marker was stored. Pure observation:
// it changes no creation, state or barrier.
struct CreationNote {
    const char* api{};
    unsigned long long seq{};
    DXGI_FORMAT format{};
    UINT flags{}, samples{}, state{};
    int heap{};
    UINT heap_flags{};
    bool tracked{}, registered{};
};
std::mutex creation_lock;
std::map<void*,CreationNote> creations;
std::atomic_ullong creation_seq{};
thread_local int creation_depth{};

void note_creation(const char* api,HRESULT hr,void** out,D3D12_RESOURCE_DIMENSION dimension,DXGI_FORMAT format,
    D3D12_RESOURCE_FLAGS flags,UINT samples,UINT state,int heap,UINT heap_flags,bool tracked,bool registered) {
    if (!detailed_log()) return;    // diagnostic-only notes (rev 7o)
    if (FAILED(hr) || !out || !*out || dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D) return;
    ID3D12Resource* resource{};
    if (FAILED(qi(*out,IID_ID3D12Resource,&resource))) return;
    const bool now=marked(resource,marker_alias_placed);
    const auto seq=++creation_seq;
    {
        const std::lock_guard guard(creation_lock);
        creations[resource]={api,seq,format,UINT(flags),samples,state,heap,heap_flags,tracked,registered};
    }
    static std::atomic_uint traced{};
    if ((flags&(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET|D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) && traced.fetch_add(1)<4096)
        log("Created #%llu %s res=%p out=%p format=%d flags=%u samples=%u state=%u heap=%d heap-flags=%x tracked=%d registered=%d marked=%d",
            seq,api,static_cast<void*>(resource),*out,int(format),unsigned(flags),samples,state,heap,heap_flags,
            int(tracked),int(registered),int(now));
    release(resource);
}

// Called for the rejected texture (and other unmarked UNDEFINED textures of the same call).
void explain_untracked(ID3D12Resource* r,const char* role) {
    if (!r) return;
    D3D12_RESOURCE_DESC desc{};
    r->lpVtbl->GetDesc(r,&desc);
    UINT value{}, marker_size=sizeof(value);
    const HRESULT marker_hr=r->lpVtbl->GetPrivateData(r,marker_alias_placed,&marker_size,&value);
    AliasResourceState s{};
    UINT state_size=0;
    const HRESULT state_hr=r->lpVtbl->GetPrivateData(r,alias_state_key,&state_size,nullptr);
    if (SUCCEEDED(state_hr) && !load_alias_state(r,s)) s={};
    if (s.states.empty()) s.states.push_back(vega::State{});
    D3D12_HEAP_PROPERTIES hp{};
    D3D12_HEAP_FLAGS hf{};
    const HRESULT heap_hr=r->lpVtbl->GetHeapProperties(r,&hp,&hf);
    ID3D12Device* device{};
    bool device_marked=false;
    void* device_vtbl{};
    if (SUCCEEDED(r->lpVtbl->GetDevice(r,IID_ID3D12Device,reinterpret_cast<void**>(&device))) && device) {
        device_marked=marked(device,marker_device);
        device_vtbl=*reinterpret_cast<void**>(device);
    }
    log("Untracked %s res=%p vtbl=%p format=%d flags=%x samples=%u mips=%u array=%u marker-hr=%08lx size=%u value=%u "
        "state-hr=%08lx size=%u state=%u known=%d heap-hr=%08lx heap=%d heap-flags=%x device=%p device-marked=%d device-vtbl=%p",
        role,static_cast<void*>(r),*reinterpret_cast<void**>(r),int(desc.Format),unsigned(desc.Flags),desc.SampleDesc.Count,
        unsigned(desc.MipLevels),unsigned(desc.DepthOrArraySize),static_cast<unsigned long>(marker_hr),marker_size,value,
        static_cast<unsigned long>(state_hr),state_size,unsigned(s.states.front()),int(s.known),static_cast<unsigned long>(heap_hr),
        int(hp.Type),unsigned(hf),static_cast<void*>(device),int(device_marked),device_vtbl);
    release(device);
    CreationNote note{};
    bool found=false;
    {
        const std::lock_guard guard(creation_lock);
        if (auto it=creations.find(r); it!=creations.end()) { note=it->second; found=true; }
    }
    if (found)
        log("  creation #%llu of %llu api=%s format=%d flags=%u samples=%u state=%u heap=%d heap-flags=%x tracked=%d registered=%d",
            note.seq,static_cast<unsigned long long>(creation_seq.load()),note.api,int(note.format),note.flags,note.samples,
            note.state,note.heap,note.heap_flags,int(note.tracked),int(note.registered));
    else if (!detailed_log()) log("  creation notes are recorded only with detailed diagnostics (fz6-vega-diagnostico.txt)");
    else log("  no creation hook ever recorded this pointer (created outside the hooked device paths)");
}

// Legacy creation APIs take an explicit initial state. Register 2D textures so that a
// later enhanced barrier with LayoutBefore=UNDEFINED resolves the real legacy state.
// Creation itself is unchanged; the native HRESULT is returned as is.
void track_legacy_texture(const char* api,HRESULT hr,void** out,D3D12_RESOURCE_DIMENSION dimension,UINT samples,
    D3D12_RESOURCE_FLAGS flags,DXGI_FORMAT format,vega::State state,bool committed_memory,bool eligible_heap,int heap,UINT heap_flags) {
    const bool simultaneous=(flags&D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)!=0;
    const bool tracked=eligible_heap && dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && samples>=1 && !simultaneous;
    // Rev 7l: a simultaneous-access 2D texture created in COMMON follows the decay rules.
    const bool decaying=eligible_heap && dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && samples==1 && simultaneous &&
        state==D3D12_RESOURCE_STATE_COMMON;
    bool registered=false;
    if (SUCCEEDED(hr) && out && *out && (tracked || decaying)) {
        ID3D12Resource* resource{};
        if (SUCCEEDED(qi(*out,IID_ID3D12Resource,&resource))) {
            if (decaying)
                registered=marked(resource,marker_decaying) || (save_alias_state(resource,{nullptr,state,true}) &&
                    mark(resource,marker_decaying));
            else registered=marked(resource,marker_alias_placed) || (save_alias_state(resource,{nullptr,state,true}) &&
                (!committed_memory || mark(resource,marker_committed)) && mark(resource,marker_alias_placed));
            if (!registered) log("%s: texture state could not be registered; it stays untracked",api);
            release(resource);
        }
    }
    // Inner calls made by the CreateXxx2/3 hooks are recorded by those hooks.
    if (!creation_depth) note_creation(api,hr,out,dimension,format,flags,samples,unsigned(state),heap,heap_flags,tracked||decaying,registered);
}

// Rev 7l. Simultaneous-access 2D texture created by the game in COMMON (or UNDEFINED, created
// in COMMON): tracked with decay rules. Other layouts keep the previous behavior.
bool decaying_request(const D3D12_RESOURCE_DESC1& desc,D3D12_BARRIER_LAYOUT layout) {
    return desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.SampleDesc.Count==1 &&
        (desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && !(desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) &&
        (layout==D3D12_BARRIER_LAYOUT_UNDEFINED || layout==D3D12_BARRIER_LAYOUT_COMMON);
}

bool register_decaying(void** out) {
    ID3D12Resource* resource{};
    if (!out || !*out || FAILED(qi(*out,IID_ID3D12Resource,&resource))) return false;
    const bool ok=save_alias_state(resource,{nullptr,D3D12_RESOURCE_STATE_COMMON,true}) && mark(resource,marker_decaying);
    release(resource);
    return ok;
}

// Rev 7l. Streaming texture: reserved, 2D, one sample, no RT/DS/UAV/video/acceleration flags.
// Created with ALLOW_SIMULTANEOUS_ACCESS in COMMON so a copy queue may upload some mips while
// other queues read the rest (legacy rules: copy queues need COMMON; simultaneous textures decay to
// COMMON after every ExecuteCommandLists and may be used by several queues at once). Contents of
// newly mapped tiles are undefined in both models. The flag is visible through GetDesc.
bool streaming_request(const D3D12_RESOURCE_DESC& desc,D3D12_BARRIER_LAYOUT layout) {
    vega::State ignored{};
    return desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.SampleDesc.Count==1 &&
        (desc.Flags & ~D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)==0 &&
        (layout==D3D12_BARRIER_LAYOUT_UNDEFINED || vega::layout_state(layout,D3D12_COMMAND_LIST_TYPE_DIRECT,ignored));
}

HRESULT STDMETHODCALLTYPE legacy_committed(ID3D12Device10* d,const D3D12_HEAP_PROPERTIES* heap,D3D12_HEAP_FLAGS flags,
    const D3D12_RESOURCE_DESC* desc,D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE* clear,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateCommittedResource,d);
    if (!fn) return E_UNEXPECTED;
    const HRESULT hr=fn(d,heap,flags,desc,state,clear,iid,out);
    if (desc && heap)
        track_legacy_texture("CreateCommittedResource",hr,out,desc->Dimension,desc->SampleDesc.Count,desc->Flags,desc->Format,state,true,
            heap->Type==D3D12_HEAP_TYPE_DEFAULT,int(heap->Type),unsigned(flags));
    return hr;
}

HRESULT STDMETHODCALLTYPE legacy_committed1(ID3D12Device10* d,const D3D12_HEAP_PROPERTIES* heap,D3D12_HEAP_FLAGS flags,
    const D3D12_RESOURCE_DESC* desc,D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE* clear,
    ID3D12ProtectedResourceSession* session,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateCommittedResource1,d);
    if (!fn) return E_UNEXPECTED;
    const HRESULT hr=fn(d,heap,flags,desc,state,clear,session,iid,out);
    if (desc && heap)
        track_legacy_texture("CreateCommittedResource1",hr,out,desc->Dimension,desc->SampleDesc.Count,desc->Flags,desc->Format,state,true,
            heap->Type==D3D12_HEAP_TYPE_DEFAULT && !session,int(heap->Type),unsigned(flags));
    return hr;
}

HRESULT STDMETHODCALLTYPE legacy_committed2(ID3D12Device10* d,const D3D12_HEAP_PROPERTIES* heap,D3D12_HEAP_FLAGS flags,
    const D3D12_RESOURCE_DESC1* desc,D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE* clear,
    ID3D12ProtectedResourceSession* session,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateCommittedResource2,d);
    if (!fn) return E_UNEXPECTED;
    const HRESULT hr=fn(d,heap,flags,desc,state,clear,session,iid,out);
    if (desc && heap)
        track_legacy_texture("CreateCommittedResource2",hr,out,desc->Dimension,desc->SampleDesc.Count,desc->Flags,desc->Format,state,true,
            heap->Type==D3D12_HEAP_TYPE_DEFAULT && !session,int(heap->Type),unsigned(flags));
    return hr;
}

HRESULT STDMETHODCALLTYPE legacy_placed(ID3D12Device10* d,ID3D12Heap* heap,UINT64 offset,const D3D12_RESOURCE_DESC* desc,
    D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE* clear,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreatePlacedResource,d);
    if (!fn) return E_UNEXPECTED;
    const HRESULT hr=fn(d,heap,offset,desc,state,clear,iid,out);
    if (desc) track_legacy_texture("CreatePlacedResource",hr,out,desc->Dimension,desc->SampleDesc.Count,desc->Flags,desc->Format,state,false,
        true,-1,0);
    return hr;
}

HRESULT STDMETHODCALLTYPE legacy_placed1(ID3D12Device10* d,ID3D12Heap* heap,UINT64 offset,const D3D12_RESOURCE_DESC1* desc,
    D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE* clear,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreatePlacedResource1,d);
    if (!fn) return E_UNEXPECTED;
    const HRESULT hr=fn(d,heap,offset,desc,state,clear,iid,out);
    if (desc) track_legacy_texture("CreatePlacedResource1",hr,out,desc->Dimension,desc->SampleDesc.Count,desc->Flags,desc->Format,state,false,
        true,-1,0);
    return hr;
}

HRESULT STDMETHODCALLTYPE committed(ID3D12Device10* d,const D3D12_HEAP_PROPERTIES* heap,D3D12_HEAP_FLAGS flags,
    const D3D12_RESOURCE_DESC1* desc,D3D12_BARRIER_LAYOUT layout,const D3D12_CLEAR_VALUE* clear,
    ID3D12ProtectedResourceSession* protected_session,UINT count,DXGI_FORMAT* formats,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateCommittedResource3,d);
    if (!fn) return E_UNEXPECTED;
    if (!marked(d,marker_device) || protected_session) {
        const HRESULT native=fn(d,heap,flags,desc,layout,clear,protected_session,count,formats,iid,out);
        if (desc && heap) note_creation(protected_session ? "CreateCommittedResource3(protected)" : "CreateCommittedResource3(unmarked-device)",
            native,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,unsigned(layout),int(heap->Type),unsigned(flags),false,false);
        return native;
    }
    if (out) *out=nullptr;
    if (!heap || !desc) return E_INVALIDARG;
    vega::State state{};
    const bool undefined_texture=layout==D3D12_BARRIER_LAYOUT_UNDEFINED && desc->Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER;
    const bool tracked=desc->Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc->SampleDesc.Count>=1 &&
        !(desc->Flags&D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && heap->Type==D3D12_HEAP_TYPE_DEFAULT;
    const bool decaying=decaying_request(*desc,layout) && heap->Type==D3D12_HEAP_TYPE_DEFAULT;
    if (count || (!decaying && (undefined_texture ? !tracked : !initial_state(*desc,heap->Type,layout,state)))) {
        log("CreateCommittedResource3 rejected dim=%d format=%d flags=%u layout=%d formats=%u heap=%d",int(desc->Dimension),
            int(desc->Format),unsigned(desc->Flags),int(layout),count,int(heap->Type));
        return E_NOTIMPL;
    }
    if (decaying) {
        ++creation_depth;
        HRESULT hr=d->lpVtbl->CreateCommittedResource2(d,heap,flags,desc,D3D12_RESOURCE_STATE_COMMON,clear,nullptr,iid,out);
        --creation_depth;
        const bool registered=SUCCEEDED(hr) && register_decaying(out);
        note_creation("CreateCommittedResource3(simultaneous)",hr,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,
            0,int(heap->Type),unsigned(flags),true,registered);
        if (SUCCEEDED(hr) && out && *out && !registered) { release(static_cast<IUnknown*>(*out)); *out=nullptr; hr=E_FAIL; }
        log("CreateCommittedResource3 simultaneous texture with decay format=%d flags=%u layout=%d hr=%08lx",int(desc->Format),
            unsigned(desc->Flags),int(layout),static_cast<unsigned long>(hr));
        return hr;
    }
    const bool trace=resource_calls.fetch_add(1)<64;
    if (trace && detailed_log()) log("CreateCommittedResource3 begin dim=%d format=%d layout=%d legacy=%u",int(desc->Dimension),int(desc->Format),
        int(layout),unsigned(state));
    ++creation_depth;
    HRESULT hr=d->lpVtbl->CreateCommittedResource2(d,heap,flags,desc,state,clear,nullptr,iid,out);
    --creation_depth;
    bool registered=false;
    if (SUCCEEDED(hr) && out && *out && tracked) {
        // Track every committed 2D texture so a later UNDEFINED LayoutBefore resolves a real StateBefore.
        ID3D12Resource* resource{};
        if (SUCCEEDED(qi(*out,IID_ID3D12Resource,&resource))) {
            registered=save_alias_state(resource,{nullptr,state,true}) && mark(resource,marker_committed) &&
                mark(resource,marker_alias_placed);
            release(resource);
        }
        if (!registered) log("CreateCommittedResource3: texture state could not be registered");
    }
    note_creation("CreateCommittedResource3",hr,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,unsigned(state),
        int(heap->Type),unsigned(flags),tracked,registered);
    if (SUCCEEDED(hr) && out && *out && tracked && undefined_texture && !registered) {
        release(static_cast<IUnknown*>(*out));
        *out=nullptr;
        hr=E_FAIL;
    }
    if ((trace && detailed_log()) || FAILED(hr)) log("CreateCommittedResource3 end hr=%08lx",static_cast<unsigned long>(hr));
    return hr;
}

HRESULT STDMETHODCALLTYPE placed(ID3D12Device10* d,ID3D12Heap* heap,UINT64 offset,const D3D12_RESOURCE_DESC1* desc,
    D3D12_BARRIER_LAYOUT layout,const D3D12_CLEAR_VALUE* clear,UINT count,DXGI_FORMAT* formats,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreatePlacedResource2,d);
    if (!fn) return E_UNEXPECTED;
    if (!marked(d,marker_device)) {
        const HRESULT native=fn(d,heap,offset,desc,layout,clear,count,formats,iid,out);
        if (desc) note_creation("CreatePlacedResource2(unmarked-device)",native,out,desc->Dimension,desc->Format,desc->Flags,
            desc->SampleDesc.Count,unsigned(layout),-1,0,false,false);
        return native;
    }
    if (out) *out=nullptr;
    if (!heap || !desc) return E_INVALIDARG;
    D3D12_HEAP_DESC heap_desc{};
    heap->lpVtbl->GetDesc(heap,&heap_desc);
    const auto& properties=heap_desc.Properties;
    vega::State state{};
    const bool undefined_texture=layout==D3D12_BARRIER_LAYOUT_UNDEFINED && desc->Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER;
    const bool tracked=desc->Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc->SampleDesc.Count>=1 &&
        !(desc->Flags&D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && !(heap_desc.Flags&D3D12_HEAP_FLAG_HARDWARE_PROTECTED);
    const bool decaying=decaying_request(*desc,layout) && properties.Type==D3D12_HEAP_TYPE_DEFAULT &&
        !(heap_desc.Flags&D3D12_HEAP_FLAG_HARDWARE_PROTECTED);
    if (count || (!decaying && (undefined_texture ? !tracked || properties.Type!=D3D12_HEAP_TYPE_DEFAULT : !initial_state(*desc,properties.Type,layout,state)))) {
        log("CreatePlacedResource2 rejected dim=%d format=%d flags=%u samples=%u layout=%d castable-formats=%u heap=%d",
            int(desc->Dimension),int(desc->Format),unsigned(desc->Flags),desc->SampleDesc.Count,int(layout),count,int(properties.Type));
        return E_NOTIMPL;
    }
    if (decaying) {
        ++creation_depth;
        HRESULT hr=d->lpVtbl->CreatePlacedResource1(d,heap,offset,desc,D3D12_RESOURCE_STATE_COMMON,clear,iid,out);
        --creation_depth;
        const bool registered=SUCCEEDED(hr) && register_decaying(out);
        note_creation("CreatePlacedResource2(simultaneous)",hr,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,
            0,int(properties.Type),unsigned(heap_desc.Flags),true,registered);
        if (SUCCEEDED(hr) && out && *out && !registered) { release(static_cast<IUnknown*>(*out)); *out=nullptr; hr=E_FAIL; }
        log("CreatePlacedResource2 simultaneous texture with decay format=%d flags=%u layout=%d hr=%08lx",int(desc->Format),
            unsigned(desc->Flags),int(layout),static_cast<unsigned long>(hr));
        return hr;
    }
    ++creation_depth;
    HRESULT hr=d->lpVtbl->CreatePlacedResource1(d,heap,offset,desc,state,clear,iid,out);
    --creation_depth;
    bool registered=false;
    if (SUCCEEDED(hr) && out && *out && tracked) {
        ID3D12Resource* resource{};
        if (SUCCEEDED(qi(*out,IID_ID3D12Resource,&resource))) {
            registered=save_alias_state(resource,{nullptr,state,true}) && mark(resource,marker_alias_placed);
            release(resource);
        }
        if (!registered) log("CreatePlacedResource2: texture state could not be registered");
    }
    note_creation("CreatePlacedResource2",hr,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,unsigned(state),
        int(properties.Type),unsigned(heap_desc.Flags),tracked,registered);
    if (SUCCEEDED(hr) && out && *out && tracked && undefined_texture && !registered) {
        release(static_cast<IUnknown*>(*out));
        *out=nullptr;
        hr=E_FAIL;
    }
    if (FAILED(hr) || detailed_log()) log("CreatePlacedResource2 native placed resource dim=%d format=%d layout=%d legacy=%u flags=%u samples=%u hr=%08lx",
        int(desc->Dimension),int(desc->Format),int(layout),unsigned(state),unsigned(desc->Flags),desc->SampleDesc.Count,
        static_cast<unsigned long>(hr));
    return hr;
}

HRESULT STDMETHODCALLTYPE reserved(ID3D12Device10* d,const D3D12_RESOURCE_DESC* desc,D3D12_BARRIER_LAYOUT layout,
    const D3D12_CLEAR_VALUE* clear,ID3D12ProtectedResourceSession* protected_session,
    UINT count,DXGI_FORMAT* formats,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateReservedResource2,d);
    if (!fn) return E_UNEXPECTED;
    if (!marked(d,marker_device) || protected_session) {
        const HRESULT native=fn(d,desc,layout,clear,protected_session,count,formats,iid,out);
        if (desc) note_creation(protected_session ? "CreateReservedResource2(protected)" : "CreateReservedResource2(unmarked-device)",
            native,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,unsigned(layout),-2,0,false,false);
        return native;
    }
    if (out) *out=nullptr;
    if (!desc) return E_INVALIDARG;
    if (!count && streaming_request(*desc,layout)) {
        D3D12_RESOURCE_DESC simultaneous=*desc;
        simultaneous.Flags|=D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
        HRESULT hr=d->lpVtbl->CreateReservedResource1(d,&simultaneous,D3D12_RESOURCE_STATE_COMMON,clear,nullptr,iid,out);
        if (SUCCEEDED(hr) && out && *out) {
            const bool registered=register_decaying(out);
            note_creation("CreateReservedResource2(streaming)",hr,out,desc->Dimension,desc->Format,simultaneous.Flags,
                desc->SampleDesc.Count,0,-2,0,true,registered);
            if (!registered) { release(static_cast<IUnknown*>(*out)); *out=nullptr; hr=E_FAIL; }
            static std::atomic_uint streaming{};
            const unsigned n=streaming.fetch_add(1);
            if (detailed_log() && (n<64 || (n&(n-1))==0))
                log("CreateReservedResource2 streaming texture #%u format=%d mips=%u size=%llux%u layout=%d hr=%08lx",n,
                    int(desc->Format),unsigned(desc->MipLevels),static_cast<unsigned long long>(desc->Width),desc->Height,int(layout),
                    static_cast<unsigned long>(hr));
            return hr;
        }
        log("CreateReservedResource2 streaming creation failed hr=%08lx format=%d; explicit-state path used",
            static_cast<unsigned long>(hr),int(desc->Format));
        if (out) *out=nullptr;
    }
    vega::State state{};
    const bool tracked=desc->Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc->SampleDesc.Count==1 &&
        !(desc->Flags&D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS);
    const bool mapped = desc->Dimension==D3D12_RESOURCE_DIMENSION_BUFFER
        ? layout==D3D12_BARRIER_LAYOUT_UNDEFINED
        : (layout==D3D12_BARRIER_LAYOUT_UNDEFINED ? tracked : vega::layout_state(layout,D3D12_COMMAND_LIST_TYPE_DIRECT,state));
    if (count || !mapped) {
        log("CreateReservedResource2 rejected dim=%d format=%d layout=%d castable-formats=%u",int(desc->Dimension),
            int(desc->Format),int(layout),count);
        return E_NOTIMPL;
    }
    // The native reserved resource stays sparse. The caller's tile mapping,
    // heap lifetime and legacy alias barriers still run on the original queue.
    HRESULT hr=d->lpVtbl->CreateReservedResource1(d,desc,state,clear,nullptr,iid,out);
    if (SUCCEEDED(hr) && out && *out && tracked) {
        ID3D12Resource* resource{};
        bool registered=false;
        if (SUCCEEDED(qi(*out,IID_ID3D12Resource,&resource))) {
            registered=save_alias_state(resource,{nullptr,state,true}) && mark(resource,marker_alias_placed);
            release(resource);
        }
        note_creation("CreateReservedResource2",hr,out,desc->Dimension,desc->Format,desc->Flags,desc->SampleDesc.Count,
            unsigned(state),-2,0,tracked,registered);
        if (!registered) {
            release(static_cast<IUnknown*>(*out));
            *out=nullptr;
            hr=E_FAIL;
        }
    }
    if (FAILED(hr) || detailed_log()) log("CreateReservedResource2 native sparse resource dim=%d format=%d layout=%d legacy=%u flags=%u hr=%08lx",
        int(desc->Dimension),int(desc->Format),int(layout),unsigned(state),unsigned(desc->Flags),static_cast<unsigned long>(hr));
    return hr;
}

std::mutex alias_state_lock;
std::mutex alias_submit_lock;
bool alias_publication_failed{};

// Per command list and tracked texture, one slot per subresource:
//  current  - state after the barriers recorded so far in this list (empty: unchanged since list start)
//  required - state this list assumed at its start (taken from the published state when recorded);
//             ExecuteCommandLists inserts fix-up transitions if the real state differs.
//  declared - the requirement was declared by the game (LayoutBefore/AccessBefore), so it already held
//             while earlier lists of the same batch ran: its fix-up goes at the start of the batch.
//             Otherwise (activation, assumed published state) it goes right before this list.
struct AliasUse {
    std::vector<std::optional<vega::State>> current;
    std::vector<std::optional<vega::State>> required;
    std::vector<char> declared;
    bool changed{};
    bool split{};  // BEGIN_ONLY without END_ONLY: the state is in flight
    void size_to(UINT count) {
        if (current.size()==count) return;
        current.assign(count,std::nullopt);
        required.assign(count,std::nullopt);
        declared.assign(count,0);
    }
};

struct AliasList : IUnknown {
    std::atomic_ulong references{1};
    std::map<ID3D12Resource*,AliasUse> uses;

    AliasList() { lpVtbl=&methods; }
    ~AliasList() { for (const auto& use : uses) release(use.first); }
    static HRESULT STDMETHODCALLTYPE query(IUnknown* p,REFIID iid,void** out) {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (!IsEqualGUID(iid,IID_IUnknown)) return E_NOINTERFACE;
        *out=p;
        add(p);
        return S_OK;
    }
    static ULONG STDMETHODCALLTYPE add(IUnknown* p) { return ++static_cast<AliasList*>(p)->references; }
    static ULONG STDMETHODCALLTYPE remove(IUnknown* p) {
        auto* record=static_cast<AliasList*>(p);
        const ULONG count=--record->references;
        if (!count) delete record;
        return count;
    }
    inline static IUnknownVtbl methods{query,add,remove};
    AliasUse& track(ID3D12Resource* resource) {
        auto [entry,inserted]=uses.try_emplace(resource);
        if (inserted) resource->lpVtbl->AddRef(resource);
        return entry->second;
    }
};

AliasList* alias_record(void* object,bool create) {
    auto* list=static_cast<ID3D12Object*>(object);
    IUnknown* data{};
    UINT size=sizeof(data);
    if (SUCCEEDED(list->lpVtbl->GetPrivateData(list,alias_list_key,&size,&data)) && data)
        return static_cast<AliasList*>(data);
    if (!create) return nullptr;
    auto* record=new AliasList;
    if (SUCCEEDED(list->lpVtbl->SetPrivateDataInterface(list,alias_list_key,record))) return record;
    release(static_cast<IUnknown*>(record));
    return nullptr;
}

bool record_alias_transitions(void* list,std::span<const D3D12_RESOURCE_BARRIER> barriers) {
    ComPtr<IUnknown> record(nullptr,release<IUnknown>);
    for (const auto& entry : barriers) {
        auto* resource=entry.Type==D3D12_RESOURCE_BARRIER_TYPE_TRANSITION ? entry.Transition.pResource : nullptr;
        if (!resource || !(marked(resource,marker_alias_placed) || marked(resource,marker_decaying))) continue;
        if (!record) record.reset(alias_record(list,true));
        if (!record) return false;
        const UINT count=subresource_count(resource);
        if (!count) return false;
        auto& usage=static_cast<AliasList*>(record.get())->track(resource);
        usage.size_to(count);
        usage.changed=true;
        if (entry.Flags&D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY) { usage.split=true; continue; }
        if (entry.Flags&D3D12_RESOURCE_BARRIER_FLAG_END_ONLY) usage.split=false;
        const UINT sub=entry.Transition.Subresource;
        if (sub==D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) {
            for (auto& slot : usage.current) slot=entry.Transition.StateAfter;
        } else if (sub<count) {
            usage.current[sub]=entry.Transition.StateAfter;
        } else {
            return false;
        }
    }
    return true;
}
// Rev 7l. Resolves one translator step for a tracked texture. Each subresource's real StateBefore
// comes from this list (current) or, if this list has not touched it yet, from the state at the
// start of the list: the published one (Before::tracked) or the one the game declares
// (Before::declared). Both become start-of-list requirements checked at submission.
// `pre` moves each subresource to the initialization (DiscardResource) or target state, `post`
// from the initialization state to the target. `discards` lists the subresources to discard
// (UINT32_MAX: the whole resource). `why` explains a refusal (diagnostics only).
struct StepBarriers {
    std::vector<D3D12_RESOURCE_BARRIER> pre, post;
    std::vector<UINT> discards;
};

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,UINT subresource,vega::State before,vega::State after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition={resource,subresource,before,after};
    return b;
}

bool record_step(AliasList& record,D3D12_COMMAND_LIST_TYPE queue,const vega::Translation::Step& step,StepBarriers& out,
    const char*& why) {
    out.pre.clear(); out.post.clear(); out.discards.clear();
    auto* resource=step.resource;
    D3D12_RESOURCE_DESC desc{};
    resource->lpVtbl->GetDesc(resource,&desc);
    const UINT count=subresource_count(resource);
    const UINT mips=desc.MipLevels, slices=desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : desc.DepthOrArraySize;
    if (!count || !mips || !slices || count%(mips*slices)) { why="subresource count unavailable"; return false; }
    const UINT planes=count/(mips*slices);
    if (step.mip+step.mips>mips || step.slice+step.slices>slices || step.plane+step.planes>planes) {
        why="step range exceeds the resource"; return false;
    }
    auto& usage=record.track(resource);
    usage.size_to(count);
    if (usage.split) { why="split transition in flight"; return false; }
    const bool decays=marked(resource,marker_decaying);
    std::vector<vega::State> published;
    const auto init=step.init==vega::Translation::Init::discard_rt ? D3D12_RESOURCE_STATE_RENDER_TARGET :
        step.init==vega::Translation::Init::discard_depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : step.target;
    std::vector<std::pair<UINT,vega::State>> befores;
    befores.reserve(size_t(step.mips)*step.slices*step.planes);
    for (UINT p=step.plane;p<step.plane+step.planes;++p)
        for (UINT a=step.slice;a<step.slice+step.slices;++a)
            for (UINT m=step.mip;m<step.mip+step.mips;++m) {
                const UINT k=m+a*mips+p*mips*slices;
                vega::State before{};
                if (usage.current[k]) {
                    before=*usage.current[k];
                } else if (step.before_mode==vega::Translation::Before::declared) {
                    before=step.before;
                    usage.required[k]=before;
                    usage.declared[k]=1;
                } else {
                    if (published.empty()) {
                        AliasResourceState submitted{};
                        if (!load_alias_state(resource,submitted)) { why="no published state"; return false; }
                        if (!submitted.known) { why="published state unknown (split transition)"; return false; }
                        // Decaying textures are in COMMON at the start of every batch.
                        published=decays ? std::vector<vega::State>(count,D3D12_RESOURCE_STATE_COMMON) : expanded(submitted,count);
                        if (published.empty()) { why="published state size mismatch"; return false; }
                    }
                    before=published[k];
                    usage.required[k]=before;
                    usage.declared[k]=0;
                }
                if (step.transition) {
                    if (!vega::queue_state(before,queue)) { why="tracked state cannot be transitioned on this queue"; return false; }
                    befores.emplace_back(k,before);
                    usage.current[k]=step.target;
                } else {
                    usage.current[k]=before;
                }
            }
    usage.changed=true;
    if (!step.transition) return true;
    const bool uniform=step.whole && befores.size()==count &&
        std::all_of(befores.begin(),befores.end(),[&](const auto& e) { return e.second==befores.front().second; });
    if (uniform) {
        if (befores.front().second!=init) out.pre.push_back(transition(resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,befores.front().second,init));
        if (init!=step.target) out.post.push_back(transition(resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,init,step.target));
        if (step.init!=vega::Translation::Init::none) out.discards.push_back(UINT32_MAX);
        return true;
    }
    for (const auto& [k,before] : befores) {
        if (before!=init) out.pre.push_back(transition(resource,k,before,init));
        if (init!=step.target) out.post.push_back(transition(resource,k,init,step.target));
        if (step.init!=vega::Translation::Init::none) out.discards.push_back(k);
    }
    if (!step.whole || step.init!=vega::Translation::Init::none) {
        static std::atomic_uint mixed{};
        const unsigned n=mixed.fetch_add(1);
        if (detailed_log() && (n<32 || (n&(n-1))==0))
            log("Tracked step per subresource #%u count=%u range=%u+%u,%u+%u,%u+%u init=%d transitions=%zu+%zu",n,count,
                step.mip,step.mips,step.slice,step.slices,step.plane,step.planes,int(step.init),out.pre.size(),out.post.size());
    }
    return true;
}

bool clear_alias_record(void* object) {
    ComPtr<IUnknown> record(alias_record(object,false),release<IUnknown>);
    auto* list=static_cast<ID3D12Object*>(object);
    return !record || SUCCEEDED(list->lpVtbl->SetPrivateDataInterface(list,alias_list_key,nullptr));
}

void STDMETHODCALLTYPE legacy_barrier(ID3D12GraphicsCommandList* list,UINT count,const D3D12_RESOURCE_BARRIER* barriers) {
    auto fn=ORIGINAL(ID3D12GraphicsCommandList,ResourceBarrier,list);
    if (!fn) return;
    try {
        {
            const std::lock_guard lock(alias_state_lock);
            if (barriers && marked(list,marker_list) && !record_alias_transitions(list,{barriers,count})) {
                reject_submission(list);
                return;
            }
        }
        fn(list,count,barriers);
    } catch (...) { reject_submission(list); }
}

// Records each distinct barrier shape once, so a run documents what the game
// requests even when every barrier is translated. Caller holds alias_state_lock.
void log_patterns(const D3D12_BARRIER_GROUP* groups,UINT count,D3D12_COMMAND_LIST_TYPE queue) {
    static std::set<std::array<UINT,9>> seen;
    if (seen.size()>=1024) return;
    for (UINT g=0;g<count;++g) {
        const auto& group=groups[g];
        for (UINT e=0;e<group.NumBarriers;++e) {
            std::array<UINT,9> key{UINT(group.Type),UINT(queue)};
            int format=0;
            if (group.Type==D3D12_BARRIER_TYPE_TEXTURE && group.pTextureBarriers) {
                const auto& b=group.pTextureBarriers[e];
                D3D12_RESOURCE_DESC desc{};
                if (b.pResource) b.pResource->lpVtbl->GetDesc(b.pResource,&desc);
                format=int(desc.Format);
                const bool whole=b.Subresources.NumMipLevels==0 && b.Subresources.IndexOrFirstMipLevel==UINT32_MAX;
                // placed= resource class (rev 7l): 0 untracked, 1 tracked, 2 tracked committed, 3 decaying (streaming)
                UINT kind=0;
                if (b.pResource && marked(b.pResource,marker_decaying)) kind=3;
                else if (b.pResource && marked(b.pResource,marker_alias_placed)) kind=marked(b.pResource,marker_committed) ? 2u : 1u;
                key={UINT(group.Type),UINT(queue),UINT(b.SyncBefore),UINT(b.SyncAfter),UINT(b.AccessBefore),UINT(b.AccessAfter),
                    (UINT(b.LayoutBefore)&0xffffu)|(UINT(b.LayoutAfter)<<16),UINT(b.Flags)|(whole?0x100u:0u)|(UINT(desc.Flags)<<12),kind};
            } else if (group.Type==D3D12_BARRIER_TYPE_BUFFER && group.pBufferBarriers) {
                const auto& b=group.pBufferBarriers[e];
                key={UINT(group.Type),UINT(queue),UINT(b.SyncBefore),UINT(b.SyncAfter),UINT(b.AccessBefore),UINT(b.AccessAfter),
                    b.Offset==0 && b.Size==UINT64_MAX,0,0};
            } else if (group.Type==D3D12_BARRIER_TYPE_GLOBAL && group.pGlobalBarriers) {
                const auto& b=group.pGlobalBarriers[e];
                key={UINT(group.Type),UINT(queue),UINT(b.SyncBefore),UINT(b.SyncAfter),UINT(b.AccessBefore),UINT(b.AccessAfter),0,0,0};
            }
            if (seen.insert(key).second)
                log("Pattern type=%u queue=%u sync=%x/%x access=%x/%x layout=%d/%d flags=%x placed=%u format=%d",key[0],key[1],key[2],key[3],
                    key[4],key[5],int(short(key[6]&0xffff)),int(short(key[6]>>16)),key[7],key[8],format);
            if (seen.size()>=1024) return;
        }
    }
}

void STDMETHODCALLTYPE barrier(ID3D12GraphicsCommandList7* list,UINT count,const D3D12_BARRIER_GROUP* groups) {
    auto fn=ORIGINAL(ID3D12GraphicsCommandList7,Barrier,list);
    if (!marked(list,marker_list)) {
        if (fn) fn(list,count,groups);
        return;
    }
    if (!count || marked(list,marker_error)) return;
    if (!groups || count>65536) {
        reject_submission(list);
        log("Barrier rejected: invalid group array, count=%u",count);
        return;
    }
    const bool trace=barrier_calls.fetch_add(1)<96;
    if (trace && detailed_log()) log("Barrier begin groups=%u",count);
    try {
        std::unique_lock lock(alias_state_lock);
        const auto queue=list->lpVtbl->GetType(list);
        if (detailed_log()) log_patterns(groups,count,queue);
        auto result=vega::translate({groups,count},queue,describe_resource);
        if (result.error) {
            reject_submission(list);
            // Every barrier of the call without translation (rev 7l), bounded per process.
            static std::atomic_uint reported{};
            for (const auto& failure : result.failures) {
                if (reported.fetch_add(1)>=512) break;
                log("Barrier rejected group=%u entry=%u: %s",failure.group,failure.entry,failure.error);
                if (failure.group>=count) continue;
                const auto& group=groups[failure.group];
                if (group.Type==D3D12_BARRIER_TYPE_TEXTURE && group.pTextureBarriers && failure.entry<group.NumBarriers) {
                    const auto& texture=group.pTextureBarriers[failure.entry];
                    const auto& r=texture.Subresources;
                    D3D12_RESOURCE_DESC desc{};
                    if (texture.pResource) texture.pResource->lpVtbl->GetDesc(texture.pResource,&desc);
                    log("Rejected texture queue=%d format=%d resource-flags=%x mips=%u slices=%u sync=%x/%x access=%x/%x layout=%d/%d flags=%x range=%u,%u,%u,%u,%u,%u class=%s",
                        int(queue),int(desc.Format),unsigned(desc.Flags),unsigned(desc.MipLevels),unsigned(desc.DepthOrArraySize),
                        unsigned(texture.SyncBefore),unsigned(texture.SyncAfter),unsigned(texture.AccessBefore),unsigned(texture.AccessAfter),
                        int(texture.LayoutBefore),int(texture.LayoutAfter),unsigned(texture.Flags),r.IndexOrFirstMipLevel,
                        r.NumMipLevels,r.FirstArraySlice,r.NumArraySlices,r.FirstPlane,r.NumPlanes,
                        !texture.pResource ? "none" : marked(texture.pResource,marker_decaying) ? "decaying" :
                        marked(texture.pResource,marker_alias_placed) ? "tracked" : "untracked");
                    if (&failure==&result.failures.front()) explain_untracked(texture.pResource,"rejected");
                } else if (group.Type==D3D12_BARRIER_TYPE_BUFFER && group.pBufferBarriers && failure.entry<group.NumBarriers) {
                    const auto& b=group.pBufferBarriers[failure.entry];
                    log("Rejected buffer queue=%d sync=%x/%x access=%x/%x offset=%llu size=%llu",int(queue),unsigned(b.SyncBefore),
                        unsigned(b.SyncAfter),unsigned(b.AccessBefore),unsigned(b.AccessAfter),
                        static_cast<unsigned long long>(b.Offset),static_cast<unsigned long long>(b.Size));
                } else if (group.Type==D3D12_BARRIER_TYPE_GLOBAL && group.pGlobalBarriers && failure.entry<group.NumBarriers) {
                    const auto& b=group.pGlobalBarriers[failure.entry];
                    log("Rejected global queue=%d sync=%x/%x access=%x/%x",int(queue),unsigned(b.SyncBefore),unsigned(b.SyncAfter),
                        unsigned(b.AccessBefore),unsigned(b.AccessAfter));
                }
            }
            return;
        }
        auto emit=ORIGINAL(ID3D12GraphicsCommandList7,ResourceBarrier,list);
        if (!emit) { reject_submission(list); return; }
        // Resolve every tracked step before emitting any GPU command.
        std::vector<StepBarriers> resolved(result.steps.size());
        if (!result.steps.empty()) {
            ComPtr<IUnknown> record(alias_record(list,true),release<IUnknown>);
            if (!record) { reject_submission(list); log("Barrier rejected: list record unavailable"); return; }
            for (size_t a=0;a<result.steps.size();++a) {
                const auto& step=result.steps[a];
                const char* why="unknown";
                if (!record_step(*static_cast<AliasList*>(record.get()),queue,step,resolved[a],why)) {
                    reject_submission(list);
                    D3D12_RESOURCE_DESC desc{};
                    step.resource->lpVtbl->GetDesc(step.resource,&desc);
                    AliasResourceState published{};
                    load_alias_state(step.resource,published);
                    log("Barrier rejected: tracked texture step failed (%s) queue=%d res=%p format=%d flags=%x mips=%u slices=%u "
                        "subresources=%u range=%u+%u,%u+%u,%u+%u mode=%d declared=%x target=%x init=%d published=%x/%zu decaying=%d",
                        why,int(queue),static_cast<void*>(step.resource),int(desc.Format),unsigned(desc.Flags),unsigned(desc.MipLevels),
                        unsigned(desc.DepthOrArraySize),subresource_count(step.resource),step.mip,step.mips,step.slice,step.slices,
                        step.plane,step.planes,int(step.before_mode),unsigned(step.before),unsigned(step.target),int(step.init),
                        published.states.empty() ? 0u : unsigned(published.states.front()),published.states.size(),
                        int(marked(step.resource,marker_decaying)));
                    return;
                }
            }
        }
        if (!record_alias_transitions(list,result.barriers)) {
            reject_submission(list);
            log("Barrier rejected: a tracked transition could not be recorded");
            return;
        }
        lock.unlock();
        // Emit in order, flushing before each DiscardResource.
        std::vector<D3D12_RESOURCE_BARRIER> batch;
        batch.reserve(result.barriers.size()+result.steps.size()*2);
        const auto flush=[&] {
            if (!batch.empty()) emit(list,static_cast<UINT>(batch.size()),batch.data());
            batch.clear();
        };
        size_t next=0;
        for (size_t a=0;a<result.steps.size();++a) {
            const auto& step=result.steps[a];
            for (;next<step.position;++next) batch.push_back(result.barriers[next]);
            auto& r=resolved[a];
            batch.insert(batch.end(),r.pre.begin(),r.pre.end());
            if (!r.discards.empty()) {
                flush();
                for (UINT k : r.discards) {
                    if (k==UINT32_MAX) {
                        list->lpVtbl->DiscardResource(list,step.resource,nullptr);
                    } else {
                        const D3D12_DISCARD_REGION region{0,nullptr,k,1};
                        list->lpVtbl->DiscardResource(list,step.resource,&region);
                    }
                }
                static std::atomic_uint activations{};
                const unsigned seen=activations.fetch_add(1);
                if (detailed_log() && (seen<64 || (seen & (seen-1))==0))
                    log("Barrier activated aliased texture #%u init=%d discards=%zu queue=%d",seen,int(step.init),r.discards.size(),int(queue));
            }
            batch.insert(batch.end(),r.post.begin(),r.post.end());
        }
        for (;next<result.barriers.size();++next) batch.push_back(result.barriers[next]);
        flush();
        if (trace && detailed_log()) log("Barrier end legacy=%zu steps=%zu",result.barriers.size(),result.steps.size());
    } catch (...) {
        reject_submission(list);
        log("Barrier rejected: allocation or translation failed");
    }
}

HRESULT STDMETHODCALLTYPE close_list(ID3D12GraphicsCommandList* list) {
    auto fn=ORIGINAL(ID3D12GraphicsCommandList,Close,list);
    if (!fn) return E_UNEXPECTED;
    if (marked(list,marker_error)) {
        if (!marked(list,marker_closed) && SUCCEEDED(fn(list))) mark(list,marker_closed);
        log("Close rejected: command list contains an unsupported barrier");
        return E_NOTIMPL;
    }
    return fn(list);
}

HRESULT STDMETHODCALLTYPE reset_list(ID3D12GraphicsCommandList* list,ID3D12CommandAllocator* allocator,ID3D12PipelineState* pipeline) {
    auto fn=ORIGINAL(ID3D12GraphicsCommandList,Reset,list);
    if (!fn) return E_UNEXPECTED;
    // Close the recorded native list without submitting it before reset. This
    // also handles callers that never called Close after a rejected barrier.
    if (marked(list,marker_error) && !marked(list,marker_closed)) {
        auto close=ORIGINAL(ID3D12GraphicsCommandList,Close,list);
        if (!close || FAILED(close(list))) return E_NOTIMPL;
    }
    HRESULT hr=fn(list,allocator,pipeline);
    const std::lock_guard lock(alias_state_lock);
    if (SUCCEEDED(hr) && !clear_alias_record(list)) { reject_submission(list); return E_FAIL; }
    if (SUCCEEDED(hr) && marked(list,marker_error)) {
        if (!mark(list,marker_error,false)) return E_FAIL;
        if (marked(list,marker_closed) && !mark(list,marker_closed,false)) return E_FAIL;
    }
    return hr;
}

bool patch_list(IUnknown* object,D3D12_COMMAND_LIST_TYPE type) {
    if (!supported_list(type)) return true;
    ID3D12GraphicsCommandList7* extended{};
    ID3D12GraphicsCommandList* base{};
    if (FAILED(qi(object,IID_ID3D12GraphicsCommandList7,&extended)) ||
        FAILED(qi(object,IID_ID3D12GraphicsCommandList,&base))) {
        release(extended);
        release(base);
        return false;
    }
    // Reject a separately returned view unless its actual vtable is one of the
    // typed views prepared here. Never patch a shorter interface by guessing.
    const bool known_view=vtable(object)==vtable(extended) || vtable(object)==vtable(base);
    const bool ok=known_view && patch(extended,{HOOK(ID3D12GraphicsCommandList7,Barrier,barrier),
        HOOK(ID3D12GraphicsCommandList7,ResourceBarrier,legacy_barrier),
        HOOK(ID3D12GraphicsCommandList7,Close,close_list),HOOK(ID3D12GraphicsCommandList7,Reset,reset_list)}) &&
        patch(base,{HOOK(ID3D12GraphicsCommandList,ResourceBarrier,legacy_barrier),
        HOOK(ID3D12GraphicsCommandList,Close,close_list),HOOK(ID3D12GraphicsCommandList,Reset,reset_list)}) &&
        mark(extended,marker_list);
    release(base);
    release(extended);
    return ok;
}

HRESULT prepare_list(void* device,D3D12_COMMAND_LIST_TYPE type,HRESULT hr,void** out) {
    if (FAILED(hr) || !out || !*out || !marked(device,marker_device)) return hr;
    if (patch_list(static_cast<IUnknown*>(*out),type)) return hr;
    release(static_cast<IUnknown*>(*out));
    *out=nullptr;
    log("CreateCommandList rejected: incomplete list interception type=%d",int(type));
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE create_list(ID3D12Device* d,UINT node,D3D12_COMMAND_LIST_TYPE type,
    ID3D12CommandAllocator* allocator,ID3D12PipelineState* pipeline,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device,CreateCommandList,d);
    return fn ? prepare_list(d,type,fn(d,node,type,allocator,pipeline,iid,out),out) : E_UNEXPECTED;
}

HRESULT STDMETHODCALLTYPE create_list1(ID3D12Device4* d,UINT node,D3D12_COMMAND_LIST_TYPE type,
    D3D12_COMMAND_LIST_FLAGS flags,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device4,CreateCommandList1,d);
    return fn ? prepare_list(d,type,fn(d,node,type,flags,iid,out),out) : E_UNEXPECTED;
}

// Small per-queue pool of command lists that carry state fix-up transitions,
// recycled through a fence. Guarded by alias_submit_lock. References are kept
// for the process lifetime so in-flight lists are never freed.
struct FixupEntry { ID3D12CommandAllocator* allocator{}; ID3D12GraphicsCommandList* list{}; UINT64 value{}; };
struct FixupPool {
    ID3D12Device* device{};
    ID3D12Fence* fence{};
    UINT64 next{1};
    std::vector<FixupEntry> entries;
    std::vector<size_t> pending;
};
std::map<ID3D12CommandQueue*,FixupPool> fixup_pools;

ID3D12CommandList* record_fixup(ID3D12CommandQueue* queue,const std::vector<D3D12_RESOURCE_BARRIER>& barriers) {
    ID3D12Device* device{};
    if (FAILED(queue->lpVtbl->GetDevice(queue,IID_ID3D12Device,reinterpret_cast<void**>(&device)))) return nullptr;
    auto& pool=fixup_pools[queue];
    if (pool.device!=device) {
        if (pool.device) pool=FixupPool{};    // stale queue address; old objects intentionally kept alive
        pool.device=device;
        if (FAILED(device->lpVtbl->CreateFence(device,0,D3D12_FENCE_FLAG_NONE,IID_ID3D12Fence,reinterpret_cast<void**>(&pool.fence))))
            return nullptr;
    } else {
        release(device);
    }
    D3D12_COMMAND_QUEUE_DESC desc{};
    queue->lpVtbl->GetDesc(queue,&desc);
    const UINT64 completed=pool.fence->lpVtbl->GetCompletedValue(pool.fence);
    FixupEntry* entry{};
    size_t index=0;
    for (;index<pool.entries.size();++index) {
        auto& candidate=pool.entries[index];
        if (candidate.value!=UINT64_MAX && candidate.value<=completed) { entry=&candidate; break; }
    }
    if (entry) {
        if (FAILED(entry->allocator->lpVtbl->Reset(entry->allocator)) ||
            FAILED(entry->list->lpVtbl->Reset(entry->list,entry->allocator,nullptr))) return nullptr;
    } else {
        if (pool.entries.size()>=64) return nullptr;
        FixupEntry created{};
        if (FAILED(pool.device->lpVtbl->CreateCommandAllocator(pool.device,desc.Type,IID_ID3D12CommandAllocator,
                reinterpret_cast<void**>(&created.allocator)))) return nullptr;
        if (FAILED(pool.device->lpVtbl->CreateCommandList(pool.device,0,desc.Type,created.allocator,nullptr,
                IID_ID3D12GraphicsCommandList,reinterpret_cast<void**>(&created.list)))) {
            release(created.allocator);
            return nullptr;
        }
        pool.entries.push_back(created);
        index=pool.entries.size()-1;
        entry=&pool.entries.back();
    }
    entry->value=UINT64_MAX;
    pool.pending.push_back(index);
    // Bypass the recording hook: these transitions are already reflected in the tracked state.
    auto emit=ORIGINAL(ID3D12GraphicsCommandList,ResourceBarrier,entry->list);
    if (!emit) return nullptr;
    emit(entry->list,static_cast<UINT>(barriers.size()),barriers.data());
    if (FAILED(entry->list->lpVtbl->Close(entry->list))) return nullptr;
    return reinterpret_cast<ID3D12CommandList*>(entry->list);
}

bool finish_fixups(ID3D12CommandQueue* queue) {
    auto& pool=fixup_pools[queue];
    const UINT64 value=pool.next++;
    const bool ok=SUCCEEDED(queue->lpVtbl->Signal(queue,pool.fence,value));
    for (size_t index : pool.pending) pool.entries[index].value=ok ? value : UINT64_MAX;
    pool.pending.clear();
    return ok;
}

// Merges per-subresource fix-ups of one resource into a single ALL_SUBRESOURCES transition when uniform.
void merge_fixes(std::vector<D3D12_RESOURCE_BARRIER>& fixes,UINT subresources) {
    if (fixes.size()!=subresources || fixes.empty()) return;
    const auto& f0=fixes.front().Transition;
    if (!std::all_of(fixes.begin(),fixes.end(),[&](const D3D12_RESOURCE_BARRIER& f) {
            return f.Transition.StateBefore==f0.StateBefore && f.Transition.StateAfter==f0.StateAfter; })) return;
    fixes.resize(1);
    fixes.front().Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
}

void STDMETHODCALLTYPE execute(ID3D12CommandQueue* queue,UINT count,ID3D12CommandList* const* lists) {
    auto fn=ORIGINAL(ID3D12CommandQueue,ExecuteCommandLists,queue);
    if (!fn) return;
    if (!marked(queue,marker_queue)) { fn(queue,count,lists); return; }
    try {
        const std::lock_guard submission(alias_submit_lock);
        std::unique_lock lock(alias_state_lock);
        D3D12_COMMAND_QUEUE_DESC queue_desc{};
        queue->lpVtbl->GetDesc(queue,&queue_desc);
        const auto type=queue_desc.Type;
        struct Published { AliasResourceState state; std::vector<char> touched; bool decays{}; };
        std::map<ID3D12Resource*,Published> final_states;
        std::vector<std::vector<D3D12_RESOURCE_BARRIER>> fixups(lists ? count : 0);
        std::vector<D3D12_RESOURCE_BARRIER> start_fixups;
        for (UINT i=0;lists && i<count;++i) {
            if (lists[i] && marked(lists[i],marker_error)) {
                reject_submission(queue);
                log("ExecuteCommandLists rejected: batch contains an untranslatable list at index=%u",i);
                return;
            }
            if (!lists[i]) continue;
            ComPtr<IUnknown> record(alias_record(lists[i],false),release<IUnknown>);
            if (!record) continue;
            if (alias_publication_failed) { reject_submission(queue); return; }
            for (const auto& [resource,usage] : static_cast<AliasList*>(record.get())->uses) {
                auto [it,inserted]=final_states.try_emplace(resource);
                auto& entry=it->second;
                auto& state=entry.state;
                if (inserted) {
                    if (!load_alias_state(resource,state)) { reject_submission(queue); return; }
                    // Rev 7l: decaying (simultaneous-access) textures are in COMMON at the start of every batch.
                    entry.decays=marked(resource,marker_decaying);
                    if (entry.decays) state.states.assign(1,D3D12_RESOURCE_STATE_COMMON), state.known=true;
                }
                // Legacy explicit texture states persist across queues; the game's fences order
                // cross-queue use, and submissions are serialized here in CPU submission order.
                if (state.queue && state.queue!=queue && !entry.decays) {
                    static std::atomic_uint switches{};
                    const unsigned n=switches.fetch_add(1);
                    if (detailed_log() && (n<16 || (n & (n-1))==0)) log("ExecuteCommandLists tracked texture changed queue #%u type=%d",n,int(type));
                }
                const UINT subresources=UINT(usage.current.size());
                if (!subresources) { state.queue=queue; continue; }
                auto actual=expanded(state,subresources);
                if (actual.empty()) {
                    reject_submission(queue);
                    log("ExecuteCommandLists rejected: published state of a tracked texture has %zu entries, list expects %u",
                        state.states.size(),subresources);
                    return;
                }
                if (entry.touched.size()!=subresources) entry.touched.assign(subresources,0);
                const bool needs_state=std::any_of(usage.required.begin(),usage.required.end(),[](const auto& s) { return s.has_value(); });
                if (needs_state && !state.known) {
                    reject_submission(queue);
                    log("ExecuteCommandLists rejected: list %u activates a texture whose state is unknown (split transition)",i);
                    return;
                }
                // Move each required subresource from its real state to the state this list assumed at its
                // start. A requirement the game declared already held while earlier lists of this batch ran,
                // so if no earlier list changed that subresource the fix-up goes at the start of the batch.
                std::vector<D3D12_RESOURCE_BARRIER> fixes, early;
                for (UINT k=0;k<subresources;++k) {
                    if (!usage.required[k] || actual[k]==*usage.required[k]) continue;
                    if (!vega::queue_state(actual[k],type) || !vega::queue_state(*usage.required[k],type)) {
                        reject_submission(queue);
                        log("ExecuteCommandLists rejected: list %u needs subresource %u of a tracked texture in state %x, but it is in "
                            "%x, which this queue type (%d) cannot transition",i,k,unsigned(*usage.required[k]),unsigned(actual[k]),int(type));
                        return;
                    }
                    D3D12_RESOURCE_BARRIER fix{};
                    fix.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    fix.Transition={resource,k,actual[k],*usage.required[k]};
                    (usage.declared[k] && !entry.touched[k] ? early : fixes).push_back(fix);
                    actual[k]=*usage.required[k];
                }
                merge_fixes(fixes,subresources);
                merge_fixes(early,subresources);
                fixups[i].insert(fixups[i].end(),fixes.begin(),fixes.end());
                start_fixups.insert(start_fixups.end(),early.begin(),early.end());
                if (usage.changed) {
                    for (UINT k=0;k<subresources;++k)
                        if (usage.current[k]) { actual[k]=*usage.current[k]; entry.touched[k]=1; }
                    state.known=!usage.split;
                }
                state.states=std::move(actual);
                state.queue=queue;
            }
        }
        if (marked(queue,marker_error)) { log("ExecuteCommandLists rejected: queue is poisoned"); return; }
        // Publication. Decaying textures and subresources used on a copy queue return to COMMON at the
        // end of the batch (legacy decay rules); other explicit states persist.
        for (auto& [resource,entry] : final_states) {
            if (entry.decays) {
                entry.state.states.assign(1,D3D12_RESOURCE_STATE_COMMON);
                entry.state.known=true;
            } else if (type==D3D12_COMMAND_LIST_TYPE_COPY) {
                for (size_t k=0;k<entry.touched.size() && k<entry.state.states.size();++k)
                    if (entry.touched[k]) entry.state.states[k]=D3D12_RESOURCE_STATE_COMMON;
            }
        }
        lock.unlock();
        std::vector<ID3D12CommandList*> merged;
        UINT fix_lists=0;
        if (!start_fixups.empty()) {
            ID3D12CommandList* fix=record_fixup(queue,start_fixups);
            if (!fix) {
                reject_submission(queue);
                log("ExecuteCommandLists rejected: could not record a fix-up transition list");
                return;
            }
            merged.push_back(fix);
            ++fix_lists;
        }
        for (UINT i=0;i<fixups.size();++i) {
            if (!fixups[i].empty()) {
                ID3D12CommandList* fix=record_fixup(queue,fixups[i]);
                if (!fix) {
                    reject_submission(queue);
                    log("ExecuteCommandLists rejected: could not record a fix-up transition list");
                    return;
                }
                merged.push_back(fix);
                ++fix_lists;
            }
            merged.push_back(lists[i]);
        }
        const bool trace=submission_calls.fetch_add(1)<48;
        if (trace && detailed_log()) log("ExecuteCommandLists begin lists=%u type=%d",count,int(type));
        if (fix_lists) {
            fn(queue,static_cast<UINT>(merged.size()),merged.data());
            if (!finish_fixups(queue)) {
                reject_submission(queue);
                log("Fix-up lists submitted but their fence could not be signaled; later work will be rejected");
            }
            static std::atomic_uint fixed{};
            const unsigned n=fixed.fetch_add(1);
            if (detailed_log() && (n<32 || (n & (n-1))==0))
                log("ExecuteCommandLists inserted %u fix-up list(s) #%u type=%d at-start=%zu",fix_lists,n,int(type),start_fixups.size());
        } else {
            fn(queue,count,lists);
        }
        if (trace && detailed_log()) log("ExecuteCommandLists end lists=%u",count);
        lock.lock();
        for (const auto& [resource,entry] : final_states) {
            if (!save_alias_state(resource,entry.state)) {
                alias_publication_failed=true;
                reject_submission(queue);
                log("Unable to publish alias state after queue submission; later work will be rejected");
                return;
            }
        }
    } catch (...) { reject_submission(queue); }
}

HRESULT STDMETHODCALLTYPE signal(ID3D12CommandQueue* queue,ID3D12Fence* fence,UINT64 value) {
    auto fn=ORIGINAL(ID3D12CommandQueue,Signal,queue);
    if (marked(queue,marker_error)) { log("Signal rejected: unsupported queue submission"); return E_NOTIMPL; }
    return fn ? fn(queue,fence,value) : E_UNEXPECTED;
}

HRESULT prepare_queue(void* device,const D3D12_COMMAND_QUEUE_DESC* desc,HRESULT hr,void** out) {
    if (FAILED(hr) || !desc || !supported_list(desc->Type) || !out || !*out || !marked(device,marker_device)) return hr;
    ID3D12CommandQueue* queue{};
    const bool ok=SUCCEEDED(qi(*out,IID_ID3D12CommandQueue,&queue)) &&
        patch(queue,{HOOK(ID3D12CommandQueue,ExecuteCommandLists,execute),HOOK(ID3D12CommandQueue,Signal,signal)}) &&
        mark(queue,marker_queue);
    release(queue);
    if (ok) return hr;
    release(static_cast<IUnknown*>(*out));
    *out=nullptr;
    log("CreateCommandQueue rejected: incomplete submission interception");
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE create_queue(ID3D12Device* d,const D3D12_COMMAND_QUEUE_DESC* desc,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device,CreateCommandQueue,d);
    return fn ? prepare_queue(d,desc,fn(d,desc,iid,out),out) : E_UNEXPECTED;
}

HRESULT STDMETHODCALLTYPE create_queue1(ID3D12Device10* d,const D3D12_COMMAND_QUEUE_DESC* desc,REFIID creator,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12Device10,CreateCommandQueue1,d);
    return fn ? prepare_queue(d,desc,fn(d,desc,creator,iid,out),out) : E_UNEXPECTED;
}

void prepare_device(void* object) {
    ID3D12Device* base{};
    if (!object || FAILED(qi(object,IID_ID3D12Device,&base))) return;
    if (!vega_adapter(base,true)) { release(base); return; }
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options{};
    HRESULT hr=base->lpVtbl->CheckFeatureSupport(base,D3D12_FEATURE_D3D12_OPTIONS12,&options,sizeof(options));
    if (!patch(base,{HOOK(ID3D12Device,CheckFeatureSupport,checked_features)})) log("feature tracing could not be installed");
    if (FAILED(hr) || options.EnhancedBarriersSupported || marked(base,marker_device)) {
        release(base);
        return;
    }
    ID3D12Device10* device10{};
    ID3D12Device4* device4{};
    const bool ready=SUCCEEDED(qi(base,IID_ID3D12Device10,&device10)) &&
        SUCCEEDED(qi(base,IID_ID3D12Device4,&device4)) &&
        patch(device10,{HOOK(ID3D12Device10,CreateCommittedResource,legacy_committed),
            HOOK(ID3D12Device10,CreatePlacedResource,legacy_placed),HOOK(ID3D12Device10,CreateCommittedResource1,legacy_committed1),
            HOOK(ID3D12Device10,CreateCommittedResource2,legacy_committed2),HOOK(ID3D12Device10,CreatePlacedResource1,legacy_placed1)}) &&
        patch(base,{HOOK(ID3D12Device,CreateCommittedResource,legacy_committed),HOOK(ID3D12Device,CreatePlacedResource,legacy_placed)}) &&
        patch(device10,{HOOK(ID3D12Device10,CreateCommittedResource3,committed),
            HOOK(ID3D12Device10,CreatePlacedResource2,placed),HOOK(ID3D12Device10,CreateReservedResource2,reserved),
            HOOK(ID3D12Device10,CreateCommandQueue1,create_queue1)}) &&
        patch(device4,{HOOK(ID3D12Device4,CreateCommandList1,create_list1)}) &&
        patch(base,{HOOK(ID3D12Device,CreateCommandList,create_list),HOOK(ID3D12Device,CreateCommandQueue,create_queue)}) &&
        mark(base,marker_device);
    log("target adapter verified, checked legacy translation=%s, full Enhanced Barriers not advertised, rev 7o, diagnostics=%s",
        ready?"ready":"off",detailed_log()?"detailed":"normal");
    release(device4);
    release(device10);
    release(base);
}

HRESULT STDMETHODCALLTYPE factory_device(ID3D12DeviceFactory* f,IUnknown* adapter,D3D_FEATURE_LEVEL level,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12DeviceFactory,CreateDevice,f);
    if (!fn) return E_UNEXPECTED;
    log("DeviceFactory::CreateDevice begin level=%04x",unsigned(level));
    HRESULT hr=fn(f,adapter,level,iid,out);
    log("DeviceFactory::CreateDevice end hr=%08lx",static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && out && *out) prepare_device(*out);
    return hr;
}

void prepare_factory(void* object) {
    ID3D12DeviceFactory* f{};
    if (object && SUCCEEDED(qi(object,IID_ID3D12DeviceFactory,&f))) {
        if (!patch(f,{HOOK(ID3D12DeviceFactory,CreateDevice,factory_device)})) log("DeviceFactory interception unavailable");
        release(f);
    }
}

HRESULT STDMETHODCALLTYPE configuration_factory(ID3D12SDKConfiguration1* config,UINT version,LPCSTR path,REFIID iid,void** out) {
    auto fn=ORIGINAL(ID3D12SDKConfiguration1,CreateDeviceFactory,config);
    if (!fn) return E_UNEXPECTED;
    log("SDKConfiguration1::CreateDeviceFactory begin version=%u",version);
    HRESULT hr=fn(config,version,path,iid,out);
    log("SDKConfiguration1::CreateDeviceFactory end hr=%08lx",static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && out && *out) prepare_factory(*out);
    return hr;
}

} // namespace

extern "C" FARPROC WINAPI GetOriginalProcByName(const char* name) {
    auto proc=system_proc<FARPROC>(name);
    if (!proc) { log("missing system D3D12 export %s",name); RaiseException(ERROR_PROC_NOT_FOUND,EXCEPTION_NONCONTINUABLE,0,nullptr); }
    return proc;
}

extern "C" FARPROC WINAPI GetOriginalProcByOrdinal(WORD ordinal) {
    auto proc=system_proc<FARPROC>(MAKEINTRESOURCEA(ordinal));
    if (!proc) { log("missing system D3D12 ordinal %u",unsigned(ordinal)); RaiseException(ERROR_PROC_NOT_FOUND,EXCEPTION_NONCONTINUABLE,0,nullptr); }
    return proc;
}

extern "C" HRESULT WINAPI D3D12CreateDevice(IUnknown* adapter,D3D_FEATURE_LEVEL level,REFIID iid,void** out) {
    auto fn=system_proc<decltype(&D3D12CreateDevice)>("D3D12CreateDevice");
    if (!fn) return E_NOTIMPL;
    log("D3D12CreateDevice begin level=%04x %s",unsigned(level),out?"create":"query");
    HRESULT hr=fn(adapter,level,iid,out);
    log("D3D12CreateDevice end hr=%08lx",static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && out && *out) prepare_device(*out);
    return hr;
}

extern "C" HRESULT WINAPI D3D12GetInterface(REFCLSID clsid,REFIID iid,void** out) {
    auto fn=system_proc<decltype(&D3D12GetInterface)>("D3D12GetInterface");
    if (!fn) return E_NOTIMPL;
    HRESULT hr=fn(clsid,iid,out);
    log("D3D12GetInterface clsid=%08lx hr=%08lx",static_cast<unsigned long>(clsid.Data1),static_cast<unsigned long>(hr));
    if (FAILED(hr) || !out || !*out) return hr;
    if (IsEqualGUID(clsid,CLSID_D3D12SDKConfiguration)) {
        ID3D12SDKConfiguration1* config{};
        if (SUCCEEDED(qi(*out,IID_ID3D12SDKConfiguration1,&config))) {
            if (!patch(config,{HOOK(ID3D12SDKConfiguration1,CreateDeviceFactory,configuration_factory)}))
                log("SDKConfiguration1 interception unavailable");
            release(config);
        }
    } else if (IsEqualGUID(clsid,clsid_device_factory)) {
        prepare_factory(*out);
    }
    return hr;
}
