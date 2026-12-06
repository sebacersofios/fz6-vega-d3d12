#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_4.h>
#include "barriers.hpp"
#include <cstddef>
#include <utility>

using namespace vega;

static_assert(offsetof(ID3D12GraphicsCommandList7Vtbl,Barrier)/sizeof(void*)==80);
static_assert(offsetof(ID3D12Device10Vtbl,CreateCommittedResource3)/sizeof(void*)==76);
static_assert(offsetof(ID3D12Device10Vtbl,CreatePlacedResource2)/sizeof(void*)==77);
static_assert(offsetof(ID3D12Device10Vtbl,CreateReservedResource2)/sizeof(void*)==78);
static_assert(offsetof(ID3D12SDKConfiguration1Vtbl,CreateDeviceFactory)/sizeof(void*)==4);
static_assert(offsetof(ID3D12DeviceFactoryVtbl,CreateDevice)/sizeof(void*)==9);
static_assert(offsetof(ID3D12Device4Vtbl,GetResourceAllocationInfo1)/sizeof(void*)==56);
static_assert(offsetof(DXGI_QUERY_VIDEO_MEMORY_INFO,AvailableForReservation)==16);
static_assert(offsetof(DXGI_QUERY_VIDEO_MEMORY_INFO,CurrentReservation)==24);

namespace {
constexpr auto direct=D3D12_COMMAND_LIST_TYPE_DIRECT;
ID3D12Resource sample_texture{}, sample_buffer{}, sample_stream{}, sample_alias{}, sample_committed{}, sample_placed{}, sample_depth{};

constexpr bool describe(ID3D12Resource* p,Shape& s) {
    if (p==&sample_texture) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,4,2,2,0}; return true; }
    if (p==&sample_buffer) { s={D3D12_RESOURCE_DIMENSION_BUFFER,1,1,1,1024}; return true; }
    if (p==&sample_stream) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,9,1,1,0}; s.decaying=true; return true; }
    if (p==&sample_alias) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,4,1,1,0}; s.placed_alias=s.render_target=true; return true; }
    if (p==&sample_committed) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,4,1,1,0}; s.placed_alias=s.render_target=s.committed=true; return true; }
    if (p==&sample_placed) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,11,2,1,0}; s.placed_alias=true; return true; }
    if (p==&sample_depth) { s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,1,1,1,0}; s.placed_alias=s.depth_alias=true; return true; }
    return false;
}

constexpr D3D12_TEXTURE_BARRIER tex(ID3D12Resource* r,D3D12_BARRIER_SYNC sb,D3D12_BARRIER_SYNC sa,D3D12_BARRIER_ACCESS ab,
    D3D12_BARRIER_ACCESS aa,D3D12_BARRIER_LAYOUT lb,D3D12_BARRIER_LAYOUT la,D3D12_BARRIER_SUBRESOURCE_RANGE range={UINT32_MAX,0,0,0,0,0},
    D3D12_TEXTURE_BARRIER_FLAGS flags=D3D12_TEXTURE_BARRIER_FLAG_NONE) {
    D3D12_TEXTURE_BARRIER b{};
    b.SyncBefore=sb; b.SyncAfter=sa; b.AccessBefore=ab; b.AccessAfter=aa; b.LayoutBefore=lb; b.LayoutAfter=la;
    b.pResource=r; b.Subresources=range; b.Flags=flags;
    return b;
}

constexpr Translation one(D3D12_TEXTURE_BARRIER b,D3D12_COMMAND_LIST_TYPE queue) {
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_TEXTURE;
    group.NumBarriers=1;
    group.pTextureBarriers=&b;
    return translate({&group,1},queue,describe);
}

constexpr auto copy=D3D12_COMMAND_LIST_TYPE_COPY;
constexpr auto compute=D3D12_COMMAND_LIST_TYPE_COMPUTE;
constexpr auto none=D3D12_BARRIER_ACCESS_NO_ACCESS;
constexpr auto copy_dest=D3D12_BARRIER_ACCESS_COPY_DEST;
constexpr auto copy_source=D3D12_BARRIER_ACCESS_COPY_SOURCE;
constexpr auto shader=D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
constexpr auto sync_copy=D3D12_BARRIER_SYNC_COPY;
constexpr auto sync_none=D3D12_BARRIER_SYNC_NONE;
constexpr auto undefined=D3D12_BARRIER_LAYOUT_UNDEFINED;
constexpr auto common=D3D12_BARRIER_LAYOUT_COMMON;
constexpr auto shader_layout=D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;

// Rev 7l: streaming upload pattern of attempt 16 and the rest of its life cycle.
constexpr bool decaying_checks() {
    // Copy queue, mips 1-8, UNDEFINED->COMMON, NONE->COPY, NO_ACCESS->COPY_DEST.
    auto r=one(tex(&sample_stream,sync_none,sync_copy,none,copy_dest,undefined,common,{1,8,0,1,0,1}),copy);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1) return false;
    const auto& s=r.steps[0];
    if (s.before_mode!=Translation::Before::tracked || !s.transition || s.target!=D3D12_RESOURCE_STATE_COPY_DEST ||
        s.whole || s.mip!=1 || s.mips!=8 || s.position!=0) return false;
    // Direct queue acquire of the whole texture for sampling.
    r=one(tex(&sample_stream,sync_none,D3D12_BARRIER_SYNC_PIXEL_SHADING,none,shader,common,shader_layout),direct);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1 || !r.steps[0].whole ||
        r.steps[0].target!=broad_read(direct)) return false;
    // Copy after copy: full flush plus a declared COPY_DEST requirement.
    r=one(tex(&sample_stream,sync_copy,sync_copy,copy_dest,copy_dest,common,common,{0,1,0,1,0,1}),copy);
    if (r.error || r.barriers.size()!=1 || r.barriers[0].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING ||
        r.steps.size()!=1 || r.steps[0].before_mode!=Translation::Before::declared ||
        r.steps[0].before!=D3D12_RESOURCE_STATE_COPY_DEST || r.steps[0].position!=1) return false;
    // Written mip read back on the copy queue.
    r=one(tex(&sample_stream,sync_copy,sync_copy,copy_dest,copy_source,common,common),copy);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1 || r.steps[0].target!=D3D12_RESOURCE_STATE_COPY_SOURCE) return false;
    // Release with SYNC_NONE: nothing (decay ends the use).
    r=one(tex(&sample_stream,sync_copy,sync_none,copy_source,none,common,common),copy);
    if (r.error || !r.barriers.empty() || !r.steps.empty()) return false;
    // Shader access on a copy queue, DISCARD on a defined layout and split barriers are refused.
    if (!one(tex(&sample_stream,sync_none,sync_copy,none,shader,undefined,common),copy).error) return false;
    if (!one(tex(&sample_stream,sync_copy,sync_copy,copy_dest,copy_dest,common,common,{UINT32_MAX,0,0,0,0,0},
        D3D12_TEXTURE_BARRIER_FLAG_DISCARD),copy).error) return false;
    return one(tex(&sample_stream,D3D12_BARRIER_SYNC_SPLIT,sync_copy,copy_dest,copy_dest,common,common),copy).error;
}

constexpr bool tracked_checks() {
    // Activation of an aliased RT on the direct queue: aliasing barrier, then a tracked step with discard.
    auto r=one(tex(&sample_alias,D3D12_BARRIER_SYNC_ALL,D3D12_BARRIER_SYNC_RENDER_TARGET,none,D3D12_BARRIER_ACCESS_RENDER_TARGET,
        undefined,D3D12_BARRIER_LAYOUT_RENDER_TARGET,{UINT32_MAX,0,0,0,0,0},D3D12_TEXTURE_BARRIER_FLAG_DISCARD),direct);
    if (r.error || r.barriers.size()!=1 || r.barriers[0].Aliasing.pResourceAfter!=&sample_alias || r.steps.size()!=1 ||
        r.steps[0].init!=Translation::Init::discard_rt || r.steps[0].position!=1 ||
        r.steps[0].before_mode!=Translation::Before::tracked) return false;
    // Partial activation (one mip) on the direct queue.
    r=one(tex(&sample_alias,D3D12_BARRIER_SYNC_ALL,D3D12_BARRIER_SYNC_RENDER_TARGET,none,D3D12_BARRIER_ACCESS_RENDER_TARGET,
        undefined,D3D12_BARRIER_LAYOUT_RENDER_TARGET,{2,1,0,1,0,1},D3D12_TEXTURE_BARRIER_FLAG_DISCARD),direct);
    if (r.error || r.steps.size()!=1 || r.steps[0].whole || r.steps[0].mip!=2) return false;
    // Aliased RT memory cannot be initialized outside the direct queue; a committed one needs no init.
    if (!one(tex(&sample_alias,D3D12_BARRIER_SYNC_ALL,D3D12_BARRIER_SYNC_COMPUTE_SHADING,none,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
        undefined,D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS),compute).error) return false;
    r=one(tex(&sample_committed,D3D12_BARRIER_SYNC_ALL,D3D12_BARRIER_SYNC_COMPUTE_SHADING,none,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
        undefined,D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS),compute);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1 || r.steps[0].init!=Translation::Init::none ||
        r.steps[0].target!=D3D12_RESOURCE_STATE_UNORDERED_ACCESS) return false;
    // Normal transition: declared StateBefore, resolved by the proxy.
    r=one(tex(&sample_alias,D3D12_BARRIER_SYNC_PIXEL_SHADING,D3D12_BARRIER_SYNC_RENDER_TARGET,shader,
        D3D12_BARRIER_ACCESS_RENDER_TARGET,shader_layout,D3D12_BARRIER_LAYOUT_RENDER_TARGET,{1,1,0,1,0,1}),direct);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1 || r.steps[0].before_mode!=Translation::Before::declared ||
        r.steps[0].before!=State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) ||
        r.steps[0].target!=D3D12_RESOURCE_STATE_RENDER_TARGET || r.steps[0].whole) return false;
    // Subresource index form maps to mip/slice/plane.
    r=one(tex(&sample_alias,D3D12_BARRIER_SYNC_PIXEL_SHADING,D3D12_BARRIER_SYNC_RENDER_TARGET,shader,
        D3D12_BARRIER_ACCESS_RENDER_TARGET,shader_layout,D3D12_BARRIER_LAYOUT_RENDER_TARGET,{3,0,0,0,0,0}),direct);
    return !r.error && r.steps.size()==1 && r.steps[0].mip==3 && r.steps[0].mips==1;
}

constexpr bool copy_queue_checks() {
    // Global COPY->COPY dependency on a copy queue: aliasing flush only (no UAV barrier there).
    D3D12_GLOBAL_BARRIER g{sync_copy,sync_copy,copy_dest,copy_dest};
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_GLOBAL;
    group.NumBarriers=1;
    group.pGlobalBarriers=&g;
    auto r=translate({&group,1},copy,describe);
    if (r.error || r.barriers.size()!=1 || r.barriers[0].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING) return false;
    // Buffer acquire and release with SYNC_NONE: promotion/decay, nothing emitted.
    D3D12_BUFFER_BARRIER b{sync_none,sync_copy,none,copy_dest,&sample_buffer,0,UINT64_MAX};
    group={};
    group.Type=D3D12_BARRIER_TYPE_BUFFER;
    group.NumBarriers=1;
    group.pBufferBarriers=&b;
    r=translate({&group,1},copy,describe);
    if (r.error || !r.barriers.empty()) return false;
    b={sync_copy,sync_none,copy_source,none,&sample_buffer,0,UINT64_MAX};
    r=translate({&group,1},copy,describe);
    if (r.error || !r.barriers.empty()) return false;
    // A tracked (explicit-state) texture cannot use shader layouts on a copy queue.
    return one(tex(&sample_alias,sync_copy,sync_copy,shader,copy_dest,shader_layout,D3D12_BARRIER_LAYOUT_COPY_DEST),copy).error;
}


// Rev 7m: LAYOUT_COMMON with shader-resource or copy accesses = legacy COMMON plus promotion: implicit on
// the copy queue (the texture stays COMMON), explicit on direct and compute queues.
// Attempt 17: placed BC4 texture (11 mips, 2 slices, created in COMMON) activated on the copy queue.
constexpr bool common_layout_checks() {
    auto r=one(tex(&sample_placed,sync_none,sync_copy,none,copy_dest,undefined,common),copy);
    if (r.error || r.barriers.size()!=1 || r.barriers[0].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING ||
        r.barriers[0].Aliasing.pResourceAfter!=&sample_placed || r.steps.size()!=1 ||
        r.steps[0].before_mode!=Translation::Before::tracked || r.steps[0].target!=D3D12_RESOURCE_STATE_COMMON ||
        !r.steps[0].whole) return false;
    // Copy after copy, copy read after copy, release: full flush, the texture stays COMMON.
    for (auto [before,after] : {std::pair{copy_dest,copy_dest},std::pair{copy_dest,copy_source},std::pair{copy_dest,none}}) {
        r=one(tex(&sample_placed,sync_copy,after==none ? sync_none : sync_copy,before,after,common,common),copy);
        if (r.error || r.barriers.size()!=1 || r.barriers[0].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING || r.steps.size()!=1 ||
            r.steps[0].before!=D3D12_RESOURCE_STATE_COMMON || r.steps[0].transition) return false;
    }
    // Direct queue: reads in COMMON become the shader-resource states, copies their copy states.
    r=one(tex(&sample_placed,sync_none,D3D12_BARRIER_SYNC_PIXEL_SHADING,none,shader,common,common),direct);
    if (r.error || r.steps.size()!=1 || r.steps[0].before!=D3D12_RESOURCE_STATE_COMMON ||
        r.steps[0].target!=alias_read_state) return false;
    r=one(tex(&sample_placed,sync_copy,sync_copy,copy_dest,copy_source,common,common),direct);
    if (r.error || r.steps.size()!=1 || r.steps[0].before!=D3D12_RESOURCE_STATE_COPY_DEST ||
        r.steps[0].target!=D3D12_RESOURCE_STATE_COPY_SOURCE) return false;
    // Untracked textures get the same mapping as a plain transition on the direct queue.
    r=one(tex(&sample_texture,sync_copy,sync_copy,copy_dest,copy_source,common,common),direct);
    if (r.error || r.barriers.size()!=1 || r.barriers[0].Transition.Subresource!=UINT32_MAX ||
        r.barriers[0].Transition.StateBefore!=D3D12_RESOURCE_STATE_COPY_DEST ||
        r.barriers[0].Transition.StateAfter!=D3D12_RESOURCE_STATE_COPY_SOURCE) return false;
    // Not promotable: shader access on a copy queue, UAV in COMMON layouts, a write mixed with reads,
    // a copy access in a non-COMMON layout that does not contain it.
    if (!one(tex(&sample_placed,sync_none,sync_copy,none,shader,undefined,common),copy).error) return false;
    if (!one(tex(&sample_placed,sync_none,D3D12_BARRIER_SYNC_COMPUTE_SHADING,none,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
        undefined,D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON),direct).error) return false;
    if (!one(tex(&sample_placed,sync_none,sync_copy,none,copy_source,undefined,D3D12_BARRIER_LAYOUT_COPY_DEST),copy).error)
        return false;
    return one(tex(&sample_placed,sync_none,sync_copy,none,D3D12_BARRIER_ACCESS(copy_dest|copy_source),undefined,common),
        copy).error;
}

// Rev 7n: GENERIC_READ layouts with reads the legacy GENERIC_READ state lacks (attempt 18: placed depth
// buffer, DEPTH_STENCIL_WRITE -> DIRECT_QUEUE_GENERIC_READ with DEPTH_STENCIL_READ|SHADER_RESOURCE).
constexpr bool generic_read_checks() {
    constexpr auto depth_write=D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE;
    constexpr auto depth_and_shader=D3D12_BARRIER_ACCESS(D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ|D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    constexpr auto depth_reads=State(D3D12_RESOURCE_STATE_DEPTH_READ|alias_read_state);
    constexpr auto sync_depth=D3D12_BARRIER_SYNC_DEPTH_STENCIL;
    constexpr auto sync_read=D3D12_BARRIER_SYNC(D3D12_BARRIER_SYNC_DEPTH_STENCIL|D3D12_BARRIER_SYNC_ALL_SHADING);
    auto r=one(tex(&sample_depth,sync_depth,sync_read,depth_write,depth_and_shader,D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE,
        D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ),direct);
    if (r.error || !r.barriers.empty() || r.steps.size()!=1 || r.steps[0].before!=D3D12_RESOURCE_STATE_DEPTH_WRITE ||
        r.steps[0].target!=depth_reads || !r.steps[0].transition) return false;
    r=one(tex(&sample_depth,sync_read,sync_depth,depth_and_shader,depth_write,D3D12_BARRIER_LAYOUT_GENERIC_READ,
        D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE),direct);
    if (r.error || r.steps.size()!=1 || r.steps[0].before!=depth_reads || r.steps[0].target!=D3D12_RESOURCE_STATE_DEPTH_WRITE)
        return false;
    // Reads the legacy GENERIC_READ state covers keep it (unchanged behavior).
    r=one(tex(&sample_placed,D3D12_BARRIER_SYNC_PIXEL_SHADING,sync_copy,shader,copy_source,D3D12_BARRIER_LAYOUT_GENERIC_READ,
        D3D12_BARRIER_LAYOUT_COPY_SOURCE),direct);
    if (r.error || r.steps.size()!=1 || r.steps[0].before!=D3D12_RESOURCE_STATE_GENERIC_READ) return false;
    // Depth reads have no compute or copy equivalent.
    if (!one(tex(&sample_depth,sync_none,D3D12_BARRIER_SYNC_COMPUTE_SHADING,none,depth_and_shader,undefined,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ),compute).error) return false;
    return one(tex(&sample_depth,sync_depth,sync_read,depth_write,D3D12_BARRIER_ACCESS(depth_and_shader|copy_dest),
        D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE,D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ),direct).error;
}

constexpr bool failure_list_checks() {
    D3D12_TEXTURE_BARRIER bad[3]={tex(&sample_stream,sync_none,sync_copy,none,shader,undefined,common),
        tex(&sample_stream,sync_none,sync_copy,none,copy_dest,undefined,common),
        tex(&sample_stream,D3D12_BARRIER_SYNC_SPLIT,sync_copy,copy_dest,copy_dest,common,common)};
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_TEXTURE;
    group.NumBarriers=3;
    group.pTextureBarriers=bad;
    auto r=translate({&group,1},copy,describe);
    return r.error && r.barriers.empty() && r.steps.empty() && r.failures.size()==2 &&
        r.failures[0].entry==0 && r.failures[1].entry==2;
}

constexpr D3D12_TEXTURE_BARRIER texture_barrier() {
    D3D12_TEXTURE_BARRIER b{};
    b.pResource=&sample_texture;
    b.AccessBefore=D3D12_BARRIER_ACCESS_COPY_DEST;
    b.AccessAfter=D3D12_BARRIER_ACCESS_COPY_SOURCE;
    b.LayoutBefore=D3D12_BARRIER_LAYOUT_COPY_DEST;
    b.LayoutAfter=D3D12_BARRIER_LAYOUT_COPY_SOURCE;
    b.SyncBefore=b.SyncAfter=D3D12_BARRIER_SYNC_COPY;
    return b;
}

constexpr D3D12_BUFFER_BARRIER buffer_barrier() {
    return {D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_COPY_DEST,
        D3D12_BARRIER_ACCESS_COPY_SOURCE,&sample_buffer,0,UINT64_MAX};
}

constexpr bool texture_checks() {
    auto b=texture_barrier();
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_TEXTURE;
    group.NumBarriers=1;
    group.pTextureBarriers=&b;
    b.Subresources={1,2,1,1,1,1};
    auto result=translate({&group,1},direct,describe);
    if (result.error || result.barriers.size()!=2 ||
        result.barriers[0].Transition.Subresource!=13 || result.barriers[1].Transition.Subresource!=14)
        return false;
    b.Subresources.NumMipLevels=UINT32_MAX;
    result=translate({&group,1},direct,describe);
    if (!result.error || !result.barriers.empty()) return false;
    b.Subresources={UINT32_MAX,0,0,0,0,0};
    result=translate({&group,1},direct,describe);
    if (result.error || result.barriers.size()!=1 || result.barriers[0].Transition.Subresource!=UINT32_MAX)
        return false;
    b.Flags=D3D12_TEXTURE_BARRIER_FLAG_DISCARD;
    result=translate({&group,1},direct,describe);
    return result.error && result.barriers.empty();
}

constexpr bool buffer_checks() {
    auto b=buffer_barrier();
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE_BUFFER;
    group.NumBarriers=1;
    group.pBufferBarriers=&b;
    auto result=translate({&group,1},D3D12_COMMAND_LIST_TYPE_COPY,describe);
    if (result.error || result.barriers.size()!=1 ||
        result.barriers[0].Transition.StateBefore!=D3D12_RESOURCE_STATE_COPY_DEST ||
        result.barriers[0].Transition.StateAfter!=D3D12_RESOURCE_STATE_COPY_SOURCE) return false;
    b.Offset=32;
    result=translate({&group,1},direct,describe);
    if (result.error || result.barriers.size()!=1 || result.barriers[0].Transition.Subresource!=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) return false;
    b.Size=4096;
    result=translate({&group,1},direct,describe);
    if (!result.error || !result.barriers.empty()) return false;
    b.Size=UINT64_MAX;
    b.Offset=0;
    b.SyncBefore=D3D12_BARRIER_SYNC_SPLIT;
    result=translate({&group,1},direct,describe);
    if (!result.error || !result.barriers.empty()) return false;
    b=buffer_barrier();
    b.AccessBefore=D3D12_BARRIER_ACCESS_RENDER_TARGET;
    result=translate({&group,1},direct,describe);
    return result.error && result.barriers.empty();
}

constexpr bool global_checks() {
    auto buffer=buffer_barrier();
    D3D12_GLOBAL_BARRIER barrier{D3D12_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW,
        D3D12_BARRIER_SYNC_COMPUTE_SHADING,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,D3D12_BARRIER_ACCESS_UNORDERED_ACCESS};
    D3D12_BARRIER_GROUP groups[2]{};
    groups[0].Type=D3D12_BARRIER_TYPE_BUFFER;
    groups[0].NumBarriers=1;
    groups[0].pBufferBarriers=&buffer;
    groups[1].Type=D3D12_BARRIER_TYPE_GLOBAL;
    groups[1].NumBarriers=1;
    groups[1].pGlobalBarriers=&barrier;
    auto result=translate(groups,direct,describe);
    if (result.error || result.barriers.size()!=2 ||
        result.barriers[1].Type!=D3D12_RESOURCE_BARRIER_TYPE_UAV || result.barriers[1].UAV.pResource)
        return false;
    barrier={D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_COPY_DEST,D3D12_BARRIER_ACCESS_COPY_SOURCE};
    result=translate(groups,direct,describe);
    if (result.error || result.barriers.size()!=3 || result.barriers[1].Type!=D3D12_RESOURCE_BARRIER_TYPE_UAV ||
        result.barriers[2].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING || result.barriers[2].Aliasing.pResourceBefore ||
        result.barriers[2].Aliasing.pResourceAfter) return false;
    barrier.SyncBefore=D3D12_BARRIER_SYNC_SPLIT;
    result=translate(groups,direct,describe);
    if (!result.error || result.group!=1 || result.entry!=0 || !result.barriers.empty()) return false;
    // Rev 7l: on a copy queue the same dependency becomes a single aliasing flush.
    barrier={D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_COPY_DEST,D3D12_BARRIER_ACCESS_COPY_SOURCE};
    result=translate(groups,D3D12_COMMAND_LIST_TYPE_COPY,describe);
    if (result.error || result.barriers.size()!=2 || result.barriers[1].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING) return false;
    barrier={D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_SYNC_COPY,D3D12_BARRIER_ACCESS_SHADER_RESOURCE,D3D12_BARRIER_ACCESS_COPY_SOURCE};
    result=translate(groups,D3D12_COMMAND_LIST_TYPE_COPY,describe);
    return result.error && result.group==1 && result.entry==0 && result.barriers.empty();
}

constexpr bool write_after_write_checks() {
    for (auto queue : {D3D12_COMMAND_LIST_TYPE_DIRECT,D3D12_COMMAND_LIST_TYPE_COMPUTE,D3D12_COMMAND_LIST_TYPE_COPY}) {
        auto b=buffer_barrier();
        b.AccessAfter=D3D12_BARRIER_ACCESS_COPY_DEST;
        D3D12_BARRIER_GROUP group{};
        group.Type=D3D12_BARRIER_TYPE_BUFFER;
        group.NumBarriers=1;
        group.pBufferBarriers=&b;
        auto result=translate({&group,1},queue,describe);
        if (result.error || result.barriers.size()!=1 || result.barriers[0].Type!=D3D12_RESOURCE_BARRIER_TYPE_ALIASING ||
            result.barriers[0].Aliasing.pResourceBefore || result.barriers[0].Aliasing.pResourceAfter) return false;
    }
    return true;
}
static_assert(write_after_write_checks(),"COPY_DEST->COPY_DEST on direct, compute and copy queues");
static_assert(texture_checks(),"texture planes, ranges, all subresources and discard");
static_assert(buffer_checks(),"copy states and rejection of partial, split and invalid accesses");
static_assert(global_checks(),"legacy global UAV and atomic rejection of unsupported global synchronization");
static_assert(decaying_checks(),"rev 7l: streaming (simultaneous-access) textures on copy and direct queues");
static_assert(tracked_checks(),"rev 7l: tracked activation, partial ranges, compute queue and declared StateBefore");
static_assert(copy_queue_checks(),"rev 7l: global and buffer barriers on copy queues, tracked texture limits");
static_assert(failure_list_checks(),"rev 7l: every rejected barrier of a call is reported");
static_assert(common_layout_checks(),"rev 7m: COMMON layout with promotable accesses (attempt 17)");
static_assert(generic_read_checks(),"rev 7n: GENERIC_READ layouts with depth reads (attempt 18)");
static_assert(!translate({},direct,describe).error);
static_assert(translate({},D3D12_COMMAND_LIST_TYPE_BUNDLE,describe).error);
}
