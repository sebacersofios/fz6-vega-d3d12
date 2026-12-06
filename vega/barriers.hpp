#pragma once

#include <d3d12.h>
#include <cstdint>
#include <span>
#include <vector>

namespace vega {

using State = D3D12_RESOURCE_STATES;

struct Shape {
    D3D12_RESOURCE_DIMENSION dimension{};
    UINT mips{};
    UINT arrays{};
    UINT planes{};
    UINT64 bytes{};
    bool placed_alias{};
    bool depth_alias{};
    bool render_target{};
    bool committed{};    // tracked texture without aliased memory
    // Rev 7l: simultaneous-access texture whose legacy state decays to COMMON at the end of
    // every ExecuteCommandLists (streaming textures). Tracked per subresource inside a batch.
    bool decaying{};
};

using Describe = bool (*)(ID3D12Resource*, Shape&);

struct Translation {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    const char* error{};
    UINT group{};
    UINT entry{};
    // Activation of an aliased texture. RT/DS textures are initialized with
    // DiscardResource in RENDER_TARGET/DEPTH_WRITE (documented legacy init).
    // Other textures carry no compression metadata; their contents stay
    // undefined, which is what UNDEFINED/DISCARD requests.
    enum class Init { none, discard_rt, discard_depth };
    // Rev 7l: every barrier on a tracked texture becomes a step. The proxy resolves the real
    // legacy StateBefore of each subresource from its tracking (this list, or the state at the
    // start of the list, checked and fixed up at submission) and emits the transitions just
    // before barriers[position].
    //  tracked  - StateBefore is whatever the tracking holds (activation: contents are discarded)
    //  declared - the game declares the state at this point; untouched subresources require it
    enum class Before { tracked, declared };
    struct Step {
        size_t position;
        ID3D12Resource* resource;
        bool whole;
        UINT mip, mips, slice, slices, plane, planes;
        Before before_mode;
        State before;       // declared state
        bool transition;    // false: no state change, only the declared requirement
        State target;
        Init init;
    };
    std::vector<Step> steps;
    struct Failure { UINT group, entry; const char* error; };
    std::vector<Failure> failures;    // every rejected barrier of the call (diagnostics, bounded)
};

// The feature bit remains native. This is a checked subset of the upstream
// layout-to-state translation, with no silent loss of a required dependency.
constexpr bool layout_state(D3D12_BARRIER_LAYOUT layout, D3D12_COMMAND_LIST_TYPE queue, State& state) {
    if (queue == D3D12_COMMAND_LIST_TYPE_BUNDLE)
        return false;
    switch (layout) {
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST:
        if (queue != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        break;
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST:
        if (queue != D3D12_COMMAND_LIST_TYPE_COMPUTE) return false;
        break;
    default:
        break;
    }
    switch (layout) {
    case D3D12_BARRIER_LAYOUT_COMMON:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON: state=D3D12_RESOURCE_STATE_COMMON; break;
    case D3D12_BARRIER_LAYOUT_GENERIC_READ:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ:
        state = queue == D3D12_COMMAND_LIST_TYPE_COMPUTE ?
            State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE)
            : D3D12_RESOURCE_STATE_GENERIC_READ;
        break;
    case D3D12_BARRIER_LAYOUT_RENDER_TARGET: state=D3D12_RESOURCE_STATE_RENDER_TARGET; break;
    case D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS: state=D3D12_RESOURCE_STATE_UNORDERED_ACCESS; break;
    case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE: state=D3D12_RESOURCE_STATE_DEPTH_WRITE; break;
    case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ: state=D3D12_RESOURCE_STATE_DEPTH_READ; break;
    case D3D12_BARRIER_LAYOUT_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE:
        state=queue == D3D12_COMMAND_LIST_TYPE_COMPUTE ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE :
            State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        break;
    case D3D12_BARRIER_LAYOUT_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE: state=D3D12_RESOURCE_STATE_COPY_SOURCE; break;
    case D3D12_BARRIER_LAYOUT_COPY_DEST:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST: state=D3D12_RESOURCE_STATE_COPY_DEST; break;
    case D3D12_BARRIER_LAYOUT_RESOLVE_SOURCE: state=D3D12_RESOURCE_STATE_RESOLVE_SOURCE; break;
    case D3D12_BARRIER_LAYOUT_RESOLVE_DEST: state=D3D12_RESOURCE_STATE_RESOLVE_DEST; break;
    default: return false;
    }
    if (queue == D3D12_COMMAND_LIST_TYPE_COPY)
        return state==D3D12_RESOURCE_STATE_COMMON || state==D3D12_RESOURCE_STATE_COPY_SOURCE || state==D3D12_RESOURCE_STATE_COPY_DEST;
    if (queue == D3D12_COMMAND_LIST_TYPE_COMPUTE)
        return (state & (D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_DEPTH_READ |
                         D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_RESOLVE_SOURCE |
                         D3D12_RESOURCE_STATE_RESOLVE_DEST)) == 0;
    return queue == D3D12_COMMAND_LIST_TYPE_DIRECT;
}

constexpr bool valid_sync(D3D12_BARRIER_SYNC sync) {
    constexpr UINT supported = D3D12_BARRIER_SYNC_ALL | D3D12_BARRIER_SYNC_DRAW |
        D3D12_BARRIER_SYNC_INDEX_INPUT | D3D12_BARRIER_SYNC_VERTEX_SHADING |
        D3D12_BARRIER_SYNC_PIXEL_SHADING | D3D12_BARRIER_SYNC_DEPTH_STENCIL |
        D3D12_BARRIER_SYNC_RENDER_TARGET | D3D12_BARRIER_SYNC_COMPUTE_SHADING |
        D3D12_BARRIER_SYNC_COPY | D3D12_BARRIER_SYNC_RESOLVE |
        D3D12_BARRIER_SYNC_EXECUTE_INDIRECT | D3D12_BARRIER_SYNC_ALL_SHADING |
        D3D12_BARRIER_SYNC_NON_PIXEL_SHADING | D3D12_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW;
    return (static_cast<UINT>(sync) & ~supported) == 0;
}

constexpr bool uav_sync(D3D12_BARRIER_SYNC sync) {
    constexpr UINT allowed = D3D12_BARRIER_SYNC_ALL | D3D12_BARRIER_SYNC_DRAW |
        D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING |
        D3D12_BARRIER_SYNC_COMPUTE_SHADING | D3D12_BARRIER_SYNC_ALL_SHADING |
        D3D12_BARRIER_SYNC_NON_PIXEL_SHADING | D3D12_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW;
    return (static_cast<UINT>(sync) & ~allowed) == 0;
}

constexpr bool access_state(D3D12_BARRIER_ACCESS access, D3D12_COMMAND_LIST_TYPE queue, State& state) {
    if (access == D3D12_BARRIER_ACCESS_COMMON || access == D3D12_BARRIER_ACCESS_NO_ACCESS) {
        state = D3D12_RESOURCE_STATE_COMMON;
        return true;
    }
    struct Mapping { D3D12_BARRIER_ACCESS access; State state; bool write; };
    const Mapping known[] = {
        {D3D12_BARRIER_ACCESS_VERTEX_BUFFER, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, false},
        {D3D12_BARRIER_ACCESS_CONSTANT_BUFFER, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, false},
        {D3D12_BARRIER_ACCESS_INDEX_BUFFER, D3D12_RESOURCE_STATE_INDEX_BUFFER, false},
        {D3D12_BARRIER_ACCESS_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET, true},
        {D3D12_BARRIER_ACCESS_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true},
        {D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE, D3D12_RESOURCE_STATE_DEPTH_WRITE, true},
        {D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ, D3D12_RESOURCE_STATE_DEPTH_READ, false},
        {D3D12_BARRIER_ACCESS_SHADER_RESOURCE, queue == D3D12_COMMAND_LIST_TYPE_COMPUTE ?
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE :
            State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE), false},
        {D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, false},
        {D3D12_BARRIER_ACCESS_COPY_DEST, D3D12_RESOURCE_STATE_COPY_DEST, true},
        {D3D12_BARRIER_ACCESS_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE, false},
        {D3D12_BARRIER_ACCESS_RESOLVE_DEST, D3D12_RESOURCE_STATE_RESOLVE_DEST, true},
        {D3D12_BARRIER_ACCESS_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, false},
    };
    UINT remaining=static_cast<UINT>(access), result=0;
    for (const auto& entry : known) {
        if ((remaining & entry.access) == 0) continue;
        if (entry.write && access != entry.access) return false;
        if (queue == D3D12_COMMAND_LIST_TYPE_COPY &&
            entry.access != D3D12_BARRIER_ACCESS_COPY_SOURCE && entry.access != D3D12_BARRIER_ACCESS_COPY_DEST) return false;
        if (queue == D3D12_COMMAND_LIST_TYPE_COMPUTE &&
            (entry.state & (D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_RENDER_TARGET |
                D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_DEPTH_WRITE |
                D3D12_RESOURCE_STATE_RESOLVE_SOURCE | D3D12_RESOURCE_STATE_RESOLVE_DEST))) return false;
        result |= entry.state;
        remaining &= ~static_cast<UINT>(entry.access);
    }
    state = State(result);
    return remaining == 0;
}

// Rev 7m. Legacy state of a texture barrier side. The COMMON layouts admit shader-resource and copy
// accesses; the legacy equivalent is COMMON plus implicit promotion, which for textures without
// simultaneous access covers exactly NON_PIXEL/PIXEL_SHADER_RESOURCE, COPY_SOURCE and COPY_DEST.
//  - direct and compute queues: the promoted state is made explicit, so the tracking knows the real state;
//  - copy queue: the texture stays in COMMON and is promoted implicitly by the copy (an explicit COPY_DEST
//    state is invalid there for the debug layer, which expects the COMMON layout on copy queues); it
//    decays back to COMMON at the end of ExecuteCommandLists, which the proxy publishes.
constexpr bool common_layout(D3D12_BARRIER_LAYOUT layout) {
    return layout==D3D12_BARRIER_LAYOUT_COMMON || layout==D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON ||
        layout==D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON;
}

constexpr bool texture_state(D3D12_BARRIER_LAYOUT layout, D3D12_BARRIER_ACCESS access, D3D12_COMMAND_LIST_TYPE queue,
    State& state) {
    if (!layout_state(layout,queue,state)) return false;
    // Rev 7n. GENERIC_READ layouts admit every read of the queue, including DEPTH_STENCIL_READ, which
    // the legacy GENERIC_READ state lacks. The accesses of a barrier bound what runs until the next
    // barrier, so when the layout's state does not cover them, the legacy state of exactly those reads
    // is used (e.g. DEPTH_READ|NON_PIXEL|PIXEL_SHADER_RESOURCE for a depth buffer that is also sampled).
    if (layout==D3D12_BARRIER_LAYOUT_GENERIC_READ || layout==D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ ||
        layout==D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ) {
        State reads{};
        if (access!=D3D12_BARRIER_ACCESS_NO_ACCESS && static_cast<UINT>(access)!=0 && access_state(access,queue,reads) &&
            (reads & (D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_RENDER_TARGET |
                D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_RESOLVE_DEST))==0 && (reads & state)!=reads)
            state=reads;
        return true;
    }
    constexpr UINT promotable=D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_SOURCE |
        D3D12_BARRIER_ACCESS_COPY_DEST;
    const UINT bits=static_cast<UINT>(access);
    if (!common_layout(layout) || queue==D3D12_COMMAND_LIST_TYPE_COPY || access==D3D12_BARRIER_ACCESS_NO_ACCESS ||
        bits==0 || (bits & ~promotable)!=0) return true;
    State promoted{};
    if (!access_state(access,queue,promoted)) return true;    // e.g. COPY_DEST with a read: stays rejected later
    state=promoted;
    return true;
}

// The legacy state covers the access, or (copy queue, COMMON layout) implicit promotion to a copy state does.
constexpr bool access_fits(State access, State state, D3D12_BARRIER_LAYOUT layout, D3D12_COMMAND_LIST_TYPE queue) {
    if ((access & state)==access) return true;
    return queue==D3D12_COMMAND_LIST_TYPE_COPY && common_layout(layout) && state==D3D12_RESOURCE_STATE_COMMON &&
        (access==D3D12_RESOURCE_STATE_COPY_DEST || access==D3D12_RESOURCE_STATE_COPY_SOURCE);
}

constexpr bool is_write(State state) {
    return (state & (D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_UNORDERED_ACCESS |
        D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_DEPTH_WRITE |
        D3D12_RESOURCE_STATE_RESOLVE_DEST)) != 0;
}

constexpr void push_transition(Translation& output, ID3D12Resource* resource, UINT subresource, State before, State after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, subresource, before, after};
    output.barriers.push_back(barrier);
}

constexpr void push_uav(Translation& output, ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = resource;
    output.barriers.push_back(barrier);
}

constexpr State alias_read_state=State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

constexpr void push_alias(Translation& output,ID3D12Resource* before,ID3D12Resource* after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    barrier.Aliasing={before,after};
    output.barriers.push_back(barrier);
}

constexpr bool valid_range(UINT from, UINT count, UINT size) {
    return count != 0 && from < size && count <= size - from;
}

// States a legacy command list of each type may name in a transition (legacy queue rules).
constexpr bool queue_state(State state, D3D12_COMMAND_LIST_TYPE queue) {
    if (queue == D3D12_COMMAND_LIST_TYPE_COPY)
        return (state & ~State(D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_COPY_DEST)) == 0;
    if (queue == D3D12_COMMAND_LIST_TYPE_COMPUTE)
        return (state & (D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_RENDER_TARGET |
            D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_RESOLVE_SOURCE |
            D3D12_RESOURCE_STATE_RESOLVE_DEST | D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_STREAM_OUT)) == 0;
    return queue == D3D12_COMMAND_LIST_TYPE_DIRECT;
}

// Every texture read a queue can perform, as one legacy state (decaying textures only).
constexpr State broad_read(D3D12_COMMAND_LIST_TYPE queue) {
    if (queue == D3D12_COMMAND_LIST_TYPE_COPY) return D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (queue == D3D12_COMMAND_LIST_TYPE_COMPUTE)
        return State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE);
    return State(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
        D3D12_RESOURCE_STATE_COPY_SOURCE);
}

// Legacy state for an access to a decaying texture: reads use broad_read, a single write uses
// its own state. NO_ACCESS is handled by the caller.
constexpr bool decay_state(D3D12_BARRIER_ACCESS access, D3D12_COMMAND_LIST_TYPE queue, State& state) {
    constexpr UINT reads = D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_SOURCE;
    const UINT bits = static_cast<UINT>(access);
    if (access == D3D12_BARRIER_ACCESS_NO_ACCESS) { state = D3D12_RESOURCE_STATE_COMMON; return true; }
    if (bits != 0 && (bits & ~reads) == 0) {
        if (queue == D3D12_COMMAND_LIST_TYPE_COPY && (bits & D3D12_BARRIER_ACCESS_SHADER_RESOURCE)) return false;
        state = broad_read(queue);
        return true;
    }
    switch (access) {
    case D3D12_BARRIER_ACCESS_RENDER_TARGET:
    case D3D12_BARRIER_ACCESS_UNORDERED_ACCESS:
    case D3D12_BARRIER_ACCESS_COPY_DEST:
    case D3D12_BARRIER_ACCESS_RESOLVE_DEST:
        return access_state(access, queue, state) && queue_state(state, queue);
    default:
        return false;
    }
}

struct Range { UINT mip, mips, slice, slices, plane, planes; bool whole; };

constexpr const char* resolve_range(const D3D12_BARRIER_SUBRESOURCE_RANGE& r, const Shape& s, Range& out) {
    if (r.NumMipLevels==0) {
        if (r.IndexOrFirstMipLevel==UINT32_MAX) { out={0,s.mips,0,s.arrays,0,s.planes,true}; return nullptr; }
        const auto total=uint64_t(s.mips)*s.arrays*s.planes;
        if (r.IndexOrFirstMipLevel>=total) return "texture subresource index out of bounds";
        const UINT index=r.IndexOrFirstMipLevel;
        out={index%s.mips,1,(index/s.mips)%s.arrays,1,index/(s.mips*s.arrays),1,total==1};
        return nullptr;
    }
    if (!valid_range(r.IndexOrFirstMipLevel,r.NumMipLevels,s.mips) ||
        !valid_range(r.FirstArraySlice,r.NumArraySlices,s.arrays) ||
        !valid_range(r.FirstPlane,r.NumPlanes,s.planes)) return "texture subresource range out of bounds";
    if (uint64_t(r.NumMipLevels)*r.NumArraySlices*r.NumPlanes > 65536) return "texture range exceeds translation capacity";
    out={r.IndexOrFirstMipLevel,r.NumMipLevels,r.FirstArraySlice,r.NumArraySlices,r.FirstPlane,r.NumPlanes,
        r.NumMipLevels==s.mips && r.NumArraySlices==s.arrays && r.NumPlanes==s.planes};
    return nullptr;
}

constexpr void push_step(Translation& output, const D3D12_TEXTURE_BARRIER& b, const Range& r, Translation::Before mode,
    State before, bool transition, State target, Translation::Init init) {
    output.steps.push_back({output.barriers.size(),b.pResource,r.whole,r.mip,r.mips,r.slice,r.slices,r.plane,r.planes,
        mode,before,transition,target,init});
}

// Rev 7l. Simultaneous-access texture (streaming textures are created this way by the proxy).
// Legacy rules used: such a texture decays to COMMON at the end of every ExecuteCommandLists on
// any queue, may be promoted from COMMON to any non-depth state, and may be used by several
// queues at once. The proxy keeps its state explicit inside a batch, so every access below runs
// in a state it was explicitly transitioned to:
//  - NO_ACCESS before (SYNC_NONE or a previous release): StateBefore is the tracked state, which
//    is COMMON at the start of each batch;
//  - an access before: the state of that access, required for untouched subresources;
//  - NO_ACCESS after: no transition; the decay ends the use.
constexpr const char* decaying_texture(Translation& output, const D3D12_TEXTURE_BARRIER& b, D3D12_COMMAND_LIST_TYPE queue,
    const Range& range) {
    if (!valid_sync(b.SyncBefore) || !valid_sync(b.SyncAfter)) return "split or unsupported synchronization on a decaying texture";
    if (b.Flags!=D3D12_TEXTURE_BARRIER_FLAG_NONE &&
        !(b.Flags==D3D12_TEXTURE_BARRIER_FLAG_DISCARD && b.LayoutBefore==D3D12_BARRIER_LAYOUT_UNDEFINED))
        return "texture barrier flags on a decaying texture";
    State ignored{}, before{}, after{};
    if ((b.LayoutBefore!=D3D12_BARRIER_LAYOUT_UNDEFINED && !layout_state(b.LayoutBefore,queue,ignored)) ||
        (b.LayoutAfter!=D3D12_BARRIER_LAYOUT_UNDEFINED && !layout_state(b.LayoutAfter,queue,ignored)))
        return "decaying texture layout is not valid on this queue";
    if (!decay_state(b.AccessBefore,queue,before) || !decay_state(b.AccessAfter,queue,after))
        return "decaying texture access has no legacy equivalent";
    const bool none_before=b.AccessBefore==D3D12_BARRIER_ACCESS_NO_ACCESS;
    const bool none_after=b.AccessAfter==D3D12_BARRIER_ACCESS_NO_ACCESS;
    if ((b.SyncBefore==D3D12_BARRIER_SYNC_NONE && !none_before) || (b.SyncAfter==D3D12_BARRIER_SYNC_NONE && !none_after))
        return "SYNC_NONE without NO_ACCESS";
    if (none_after) {
        // A later access in the same batch (SyncAfter != NONE) waits for the earlier ones; a
        // null/null aliasing barrier completes and flushes all prior work (superset).
        if (b.SyncBefore!=D3D12_BARRIER_SYNC_NONE && b.SyncAfter!=D3D12_BARRIER_SYNC_NONE)
            push_alias(output,nullptr,nullptr);
        return nullptr;
    }
    // Activation after other work in this batch: the memory (tiles) may have been used by another
    // resource; the legacy aliasing barrier orders that work (reserved and placed resources).
    if (b.LayoutBefore==D3D12_BARRIER_LAYOUT_UNDEFINED && b.SyncBefore!=D3D12_BARRIER_SYNC_NONE) {
        push_alias(output,nullptr,b.pResource);
    } else if (b.SyncBefore!=D3D12_BARRIER_SYNC_NONE && (is_write(after) || (!none_before && is_write(before))) &&
        (none_before || before==after)) {
        // Write hazards that a transition might not cover (same legacy state, or a state unknown here).
        if (!none_before && before==D3D12_RESOURCE_STATE_UNORDERED_ACCESS && after==before &&
            uav_sync(b.SyncBefore) && uav_sync(b.SyncAfter))
            push_uav(output,b.pResource);
        else
            push_alias(output,nullptr,nullptr);
    }
    push_step(output,b,range,none_before ? Translation::Before::tracked : Translation::Before::declared,before,true,after,
        Translation::Init::none);
    return nullptr;
}

// Texture with tracked legacy state (placed, committed or reserved, explicit states that persist).
constexpr const char* tracked_texture(Translation& output, const D3D12_TEXTURE_BARRIER& b, D3D12_COMMAND_LIST_TYPE queue,
    const Shape& s, const Range& range) {
    if (!valid_sync(b.SyncBefore) || !valid_sync(b.SyncAfter)) return "split or unsupported texture synchronization";
    State before{}, after{}, access_before{}, access_after{};
    // Activation (UNDEFINED -> X) on any queue and range: the real StateBefore comes from the tracking.
    if ((b.Flags==D3D12_TEXTURE_BARRIER_FLAG_DISCARD || b.Flags==D3D12_TEXTURE_BARRIER_FLAG_NONE) &&
        b.LayoutBefore==D3D12_BARRIER_LAYOUT_UNDEFINED && b.AccessBefore==D3D12_BARRIER_ACCESS_NO_ACCESS) {
        if (!texture_state(b.LayoutAfter,b.AccessAfter,queue,after) || !access_state(b.AccessAfter,queue,access_after) ||
            !access_fits(access_after,after,b.LayoutAfter,queue))
            return "activation target has no legacy equivalent on this queue";
        auto kind=Translation::Init::none;
        if (s.depth_alias || s.render_target) {
            // RT/DS memory reused by another resource needs Clear, Copy or Discard; DiscardResource
            // works in RENDER_TARGET/DEPTH_WRITE, which only the direct queue can use.
            if (queue==D3D12_COMMAND_LIST_TYPE_DIRECT)
                kind=s.depth_alias ? Translation::Init::discard_depth : Translation::Init::discard_rt;
            else if (!s.committed)
                return "activation of an aliased render target or depth texture outside the direct queue";
        }
        if (!s.committed)
            push_alias(output,nullptr,b.pResource);
        push_step(output,b,range,Translation::Before::tracked,{},true,after,kind);
        return nullptr;
    }
    // Deactivation: the legacy resource keeps its state (tracked); the aliasing barrier orders the
    // prior accesses. Committed textures: the later activation transition orders access.
    if (b.Flags==D3D12_TEXTURE_BARRIER_FLAG_NONE && b.LayoutAfter==D3D12_BARRIER_LAYOUT_UNDEFINED &&
        b.AccessAfter==D3D12_BARRIER_ACCESS_NO_ACCESS) {
        if (!texture_state(b.LayoutBefore,b.AccessBefore,queue,before) || !access_state(b.AccessBefore,queue,access_before) ||
            !access_fits(access_before,before,b.LayoutBefore,queue))
            return "deactivation source has no legacy equivalent on this queue";
        if (!s.committed)
            push_alias(output,b.pResource,nullptr);
        return nullptr;
    }
    if (b.Flags!=D3D12_TEXTURE_BARRIER_FLAG_NONE) return "discard or texture flags have no verified equivalent";
    if (!texture_state(b.LayoutBefore,b.AccessBefore,queue,before) || !texture_state(b.LayoutAfter,b.AccessAfter,queue,after) ||
        !access_state(b.AccessBefore,queue,access_before) || !access_state(b.AccessAfter,queue,access_after))
        return "unsupported texture layout, queue or access";
    if (!access_fits(access_before,before,b.LayoutBefore,queue) || !access_fits(access_after,after,b.LayoutAfter,queue))
        return "texture access is not representable by the corresponding legacy state";
    if (before==after) {
        if (before==D3D12_RESOURCE_STATE_UNORDERED_ACCESS && uav_sync(b.SyncBefore) && uav_sync(b.SyncAfter))
            push_uav(output,b.pResource);
        else if (is_write(access_before) || is_write(access_after))
            push_alias(output,nullptr,nullptr);    // write-after-write in one layout: full flush, superset
        push_step(output,b,range,Translation::Before::declared,before,false,before,Translation::Init::none);
        return nullptr;
    }
    push_step(output,b,range,Translation::Before::declared,before,true,after,Translation::Init::none);
    return nullptr;
}

constexpr const char* texture(Translation& output, const D3D12_TEXTURE_BARRIER& b, D3D12_COMMAND_LIST_TYPE queue, Describe describe) {
    Shape s{};
    State before{}, after{}, access_before{}, access_after{};
    if (!b.pResource || !describe(b.pResource,s) || s.dimension==D3D12_RESOURCE_DIMENSION_BUFFER ||
            !s.mips || !s.arrays || !s.planes) return "texture description or plane count unavailable";
    Range range{};
    if (auto error=resolve_range(b.Subresources,s,range)) return error;
    if (s.decaying) return decaying_texture(output,b,queue,range);
    if (s.placed_alias) return tracked_texture(output,b,queue,s,range);
    // Untracked texture: StateBefore comes from LayoutBefore.
    const auto& r=b.Subresources;
    if (b.Flags != D3D12_TEXTURE_BARRIER_FLAG_NONE) return "discard or texture flags have no verified equivalent";
    if (!valid_sync(b.SyncBefore) || !valid_sync(b.SyncAfter)) return "split or unsupported texture synchronization";
    if (!texture_state(b.LayoutBefore,b.AccessBefore,queue,before) || !texture_state(b.LayoutAfter,b.AccessAfter,queue,after) ||
        !access_state(b.AccessBefore,queue,access_before) || !access_state(b.AccessAfter,queue,access_after))
        return "unsupported texture layout, queue or access";
    // COMMON textures may be accessed from several states in the enhanced model.
    // Refuse that implicit dependency instead of guessing a StateBefore.
    if (!access_fits(access_before,before,b.LayoutBefore,queue) || !access_fits(access_after,after,b.LayoutAfter,queue))
        return "texture access is not representable by the corresponding legacy state";
    if (before==after) {
        if (before==D3D12_RESOURCE_STATE_UNORDERED_ACCESS && uav_sync(b.SyncBefore) && uav_sync(b.SyncAfter)) {
            push_uav(output,b.pResource);
            return nullptr;
        }
        if (!is_write(access_before) && !is_write(access_after)) return nullptr;
        // Write-after-write in one layout (e.g. back-to-back copies): a null/null aliasing
        // barrier waits for and flushes all prior work, a superset of the dependency.
        push_alias(output,nullptr,nullptr);
        return nullptr;
    }
    if (r.NumMipLevels==0) {
        push_transition(output,b.pResource,r.IndexOrFirstMipLevel,before,after);
        return nullptr;
    }
    for (UINT p=0;p<r.NumPlanes;++p)
        for (UINT a=0;a<r.NumArraySlices;++a)
            for (UINT m=0;m<r.NumMipLevels;++m) {
                const auto index=(r.IndexOrFirstMipLevel+m) + (r.FirstArraySlice+a)*uint64_t(s.mips) +
                    (r.FirstPlane+p)*uint64_t(s.mips)*s.arrays;
                if (index>=UINT32_MAX) return "texture subresource index exceeds the legacy range";
                push_transition(output,b.pResource,static_cast<UINT>(index),before,after);
            }
    return nullptr;
}

constexpr const char* buffer(Translation& output, const D3D12_BUFFER_BARRIER& b, D3D12_COMMAND_LIST_TYPE queue, Describe describe) {
    Shape s{};
    State before{},after{};
    if (!b.pResource || !describe(b.pResource,s) || s.dimension!=D3D12_RESOURCE_DIMENSION_BUFFER) return "invalid buffer resource";
    // A partial range is synchronized through the whole buffer (legacy buffer
    // transitions have no range); this is a superset of the requested dependency.
    if (b.Size!=UINT64_MAX && (b.Size==0 || b.Offset>s.bytes || b.Size>s.bytes-b.Offset)) return "buffer barrier range out of bounds";
    constexpr UINT texture_only=D3D12_BARRIER_ACCESS_RENDER_TARGET | D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ |
        D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE | D3D12_BARRIER_ACCESS_RESOLVE_SOURCE | D3D12_BARRIER_ACCESS_RESOLVE_DEST;
    constexpr UINT no_access=D3D12_BARRIER_ACCESS_NO_ACCESS;
    if ((b.AccessBefore!=no_access && (b.AccessBefore & texture_only)) ||
        (b.AccessAfter!=no_access && (b.AccessAfter & texture_only))) return "texture-only access used for a buffer";
    if (!valid_sync(b.SyncBefore) || !valid_sync(b.SyncAfter) ||
        !access_state(b.AccessBefore,queue,before) || !access_state(b.AccessAfter,queue,after))
        return "unsupported buffer synchronization or access";
    if ((b.SyncBefore==D3D12_BARRIER_SYNC_NONE && b.AccessBefore!=no_access) ||
        (b.SyncAfter==D3D12_BARRIER_SYNC_NONE && b.AccessAfter!=no_access)) return "SYNC_NONE without NO_ACCESS";
    // Rev 7l. Buffers decay to COMMON at the end of every ExecuteCommandLists and may be promoted
    // from COMMON to any state. SYNC_NONE before: no earlier access or barrier in this batch, so
    // the buffer is in COMMON and its first access promotes it. SYNC_NONE after: no later access
    // in this batch; the decay ends the use.
    if (b.SyncBefore==D3D12_BARRIER_SYNC_NONE || b.SyncAfter==D3D12_BARRIER_SYNC_NONE) return nullptr;
    if (before!=after) {
        // The checked implementation covers only two explicit states. COMMON
        // and NO_ACCESS require knowledge of promotion/decay across submits.
        if (before==D3D12_RESOURCE_STATE_COMMON || after==D3D12_RESOURCE_STATE_COMMON)
            return "buffer transition needs implicit-state tracking";
        push_transition(output,b.pResource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after);
        return nullptr;
    }
    if (before==D3D12_RESOURCE_STATE_UNORDERED_ACCESS && uav_sync(b.SyncBefore) && uav_sync(b.SyncAfter)) {
        push_uav(output,b.pResource);
        return nullptr;
    }
    if (!is_write(before)) return nullptr;
    push_alias(output,nullptr,nullptr);    // full write-after-write dependency
    return nullptr;
}

constexpr const char* global(Translation& output, const D3D12_GLOBAL_BARRIER& b, D3D12_COMMAND_LIST_TYPE queue) {
    if (queue != D3D12_COMMAND_LIST_TYPE_COPY &&
        b.AccessBefore==D3D12_BARRIER_ACCESS_UNORDERED_ACCESS && b.AccessAfter==D3D12_BARRIER_ACCESS_UNORDERED_ACCESS &&
        uav_sync(b.SyncBefore) && uav_sync(b.SyncAfter)) {
        push_uav(output,nullptr);
        return nullptr;
    }
    // Any other global dependency: a null UAV barrier orders UAV writes and a
    // null/null aliasing barrier makes every prior write available (full flush).
    // This over-synchronizes but never drops the requested dependency. Copy queues
    // have no UAV barriers; their dependencies are copies, flushed by the aliasing barrier.
    State ignored{};
    if (valid_sync(b.SyncBefore) && valid_sync(b.SyncAfter) &&
        access_state(b.AccessBefore,queue,ignored) && access_state(b.AccessAfter,queue,ignored)) {
        if (b.SyncBefore==D3D12_BARRIER_SYNC_NONE || b.SyncAfter==D3D12_BARRIER_SYNC_NONE)
            return nullptr;    // no execution dependency requested
        if (queue != D3D12_COMMAND_LIST_TYPE_COPY)
            push_uav(output,nullptr);
        push_alias(output,nullptr,nullptr);
        return nullptr;
    }
    return "global dependency has no legacy equivalent";
}

// On failure, every remaining barrier of the call is still checked so the log lists all
// barriers without translation (Translation::failures); the output keeps no barrier.
constexpr Translation translate(std::span<const D3D12_BARRIER_GROUP> groups, D3D12_COMMAND_LIST_TYPE queue, Describe describe) {
    Translation output;
    if (queue!=D3D12_COMMAND_LIST_TYPE_DIRECT && queue!=D3D12_COMMAND_LIST_TYPE_COMPUTE && queue!=D3D12_COMMAND_LIST_TYPE_COPY)
        return {{},"unsupported command list type",0,0,{},{}};
    if (groups.size()>65536) return {{},"barrier batch exceeds translation capacity",0,0,{},{}};
    UINT entries=0;
    for (UINT group=0;group<groups.size();++group) {
        const auto& current=groups[group];
        if (current.NumBarriers>65536-entries) {
            output.failures.push_back({group,0,"barrier batch exceeds translation capacity"});
            break;
        }
        entries+=current.NumBarriers;
        const bool known=current.Type==D3D12_BARRIER_TYPE_TEXTURE || current.Type==D3D12_BARRIER_TYPE_BUFFER ||
            current.Type==D3D12_BARRIER_TYPE_GLOBAL;
        const bool present=(current.Type==D3D12_BARRIER_TYPE_TEXTURE && current.pTextureBarriers) ||
            (current.Type==D3D12_BARRIER_TYPE_BUFFER && current.pBufferBarriers) ||
            (current.Type==D3D12_BARRIER_TYPE_GLOBAL && current.pGlobalBarriers);
        if (current.NumBarriers && (!known || !present)) {
            if (output.failures.size()<64)
                output.failures.push_back({group,0,known ? "null barrier array" : "unknown barrier group"});
            continue;
        }
        for (UINT entry=0;entry<current.NumBarriers;++entry) {
            const char* error=nullptr;
            switch (current.Type) {
            case D3D12_BARRIER_TYPE_TEXTURE: error=texture(output,current.pTextureBarriers[entry],queue,describe); break;
            case D3D12_BARRIER_TYPE_BUFFER: error=buffer(output,current.pBufferBarriers[entry],queue,describe); break;
            default: error=global(output,current.pGlobalBarriers[entry],queue); break;
            }
            if (!error && output.barriers.size()>65536) error="barrier batch exceeds translation capacity";
            if (error && output.failures.size()<64) output.failures.push_back({group,entry,error});
        }
    }
    if (!output.failures.empty()) {
        Translation failed;
        failed.error=output.failures.front().error;
        failed.group=output.failures.front().group;
        failed.entry=output.failures.front().entry;
        failed.failures=std::move(output.failures);
        return failed;
    }
    return output;
}

} // namespace vega
