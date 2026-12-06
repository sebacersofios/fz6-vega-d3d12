// Compile-time coverage of the translator over every barrier pattern recorded in Forza (attempts 8-19).
// Checked with: g++ -std=c++20 -fsyntax-only vega/pattern_coverage.cpp (run by build-vega.ps1).
// (A runtime harness would be a new unsigned executable, which Smart App Control blocks.)
// patterns-8-19.inc is generated from patterns-8-19.txt:
//   awk '/^Pattern/{...}' (see HANDOFF.md) -> {type,queue,sync_before,sync_after,access_before,access_after,flags,placed,layout_before,layout_after}
// Each pattern is rebuilt as a barrier on a mock resource of the recorded class (placed=0 untracked,
// 1 tracked, 2 tracked committed, 3 decaying) with the recorded RT/DS resource flags. Texture patterns
// whose resource has no RT/DS/UAV flag are also checked as decaying (streaming) textures.
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "barriers.hpp"

using namespace vega;

namespace {
struct Pattern { UINT type,queue,sync_before,sync_after,access_before,access_after,flags,placed; int layout_before,layout_after; };

constexpr Pattern patterns[]={
#include "patterns-8-19.inc"
};

// Mock resources: [class 0..3][RT][DS] textures and one buffer.
ID3D12Resource textures[4][2][2]{}, mock_buffer{};

constexpr bool describe(ID3D12Resource* p,Shape& s) {
    if (p==&mock_buffer) { s={D3D12_RESOURCE_DIMENSION_BUFFER,1,1,1,65536}; return true; }
    for (int k=0; k<4; ++k) for (int rt=0; rt<2; ++rt) for (int ds=0; ds<2; ++ds)
        if (p==&textures[k][rt][ds]) {
            s={D3D12_RESOURCE_DIMENSION_TEXTURE2D,4,1,1,0};
            s.render_target=rt; s.depth_alias=ds;
            s.placed_alias=k==1 || k==2; s.committed=k==2; s.decaying=k==3;
            return true;
        }
    return false;
}

constexpr bool no_view_flags(const Pattern& p) {
    const UINT resource_flags=p.flags>>12;
    return (resource_flags&(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET|D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL|
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))==0;
}

constexpr const char* run(const Pattern& p,int kind) {
    const UINT resource_flags=p.flags>>12;
    ID3D12Resource* texture=&textures[kind][(resource_flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)!=0]
        [(resource_flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)!=0];
    D3D12_BARRIER_GROUP group{};
    group.Type=D3D12_BARRIER_TYPE(p.type);
    group.NumBarriers=1;
    D3D12_TEXTURE_BARRIER t{};
    D3D12_BUFFER_BARRIER b{};
    D3D12_GLOBAL_BARRIER g{};
    if (p.type==D3D12_BARRIER_TYPE_TEXTURE) {
        t.SyncBefore=D3D12_BARRIER_SYNC(p.sync_before); t.SyncAfter=D3D12_BARRIER_SYNC(p.sync_after);
        t.AccessBefore=D3D12_BARRIER_ACCESS(p.access_before); t.AccessAfter=D3D12_BARRIER_ACCESS(p.access_after);
        t.LayoutBefore=D3D12_BARRIER_LAYOUT(p.layout_before); t.LayoutAfter=D3D12_BARRIER_LAYOUT(p.layout_after);
        t.pResource=texture;
        t.Subresources=(p.flags&0x100) ? D3D12_BARRIER_SUBRESOURCE_RANGE{UINT32_MAX,0,0,0,0,0} : D3D12_BARRIER_SUBRESOURCE_RANGE{1,1,0,1,0,1};
        t.Flags=D3D12_TEXTURE_BARRIER_FLAGS(p.flags&0xff);
        group.pTextureBarriers=&t;
    } else if (p.type==D3D12_BARRIER_TYPE_BUFFER) {
        // layout_before holds "whole buffer" in the recorded key.
        b.SyncBefore=D3D12_BARRIER_SYNC(p.sync_before); b.SyncAfter=D3D12_BARRIER_SYNC(p.sync_after);
        b.AccessBefore=D3D12_BARRIER_ACCESS(p.access_before); b.AccessAfter=D3D12_BARRIER_ACCESS(p.access_after);
        b.pResource=&mock_buffer; b.Offset=0; b.Size=p.layout_before ? UINT64_MAX : 256;
        group.pBufferBarriers=&b;
    } else {
        g.SyncBefore=D3D12_BARRIER_SYNC(p.sync_before); g.SyncAfter=D3D12_BARRIER_SYNC(p.sync_after);
        g.AccessBefore=D3D12_BARRIER_ACCESS(p.access_before); g.AccessAfter=D3D12_BARRIER_ACCESS(p.access_after);
        group.pGlobalBarriers=&g;
    }
    return translate({&group,1},D3D12_COMMAND_LIST_TYPE(p.queue),describe).error;
}

constexpr bool same_barrier(const Pattern& p,const Pattern& q) {
    return q.type==p.type && q.queue==p.queue && q.sync_before==p.sync_before && q.sync_after==p.sync_after &&
        q.access_before==p.access_before && q.access_after==p.access_after && q.layout_before==p.layout_before &&
        q.layout_after==p.layout_after;
}

// A pattern recorded under an older classification of its texture, whose current classification was
// also recorded (and translates):
//  - untracked (placed=0) RT/DS textures before rev 7j tracked every eligible 2D texture -> placed 1 or 2;
//  - attempt 16's reserved streaming texture (placed=1, resource flags 0) -> rev 7l creates it with
//    ALLOW_SIMULTANEOUS_ACCESS as a decaying texture (placed=3, resource flags 0x20), recorded in attempt 17.
constexpr bool superseded(int i) {
    const Pattern& p=patterns[i];
    if (p.type!=D3D12_BARRIER_TYPE_TEXTURE) return false;
    for (const auto& q : patterns) {
        if (!same_barrier(p,q) || run(q,int(q.placed))) continue;
        if (p.placed==0 && (q.placed==1 || q.placed==2) && q.flags==p.flags) return true;
        if (p.placed==1 && (p.flags>>12)==0 && q.placed==3 && q.flags==(p.flags|(D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS<<12)))
            return true;
    }
    return false;
}

// Index of the first rejected pattern as recorded (and not superseded), or -1.
constexpr int first_rejected() {
    for (int i=0; i<int(std::size(patterns)); ++i)
        if (run(patterns[i],int(patterns[i].placed)) && !superseded(i)) return i;
    return -1;
}

constexpr int rejected_superseded() {
    int n=0;
    for (int i=0; i<int(std::size(patterns)); ++i) n+=run(patterns[i],int(patterns[i].placed)) && superseded(i);
    return n;
}

// Index of the first view-less texture pattern rejected when its texture is decaying, or -1.
constexpr int first_rejected_as_decaying() {
    for (int i=0; i<int(std::size(patterns)); ++i)
        if (patterns[i].type==D3D12_BARRIER_TYPE_TEXTURE && no_view_flags(patterns[i]) && run(patterns[i],3)) return i;
    return -1;
}

constexpr int count(int type,int queue) {
    int n=0;
    for (const auto& p : patterns) n+=int(p.type)==type && int(p.queue)==queue;
    return n;
}

constexpr int decaying_candidates() {
    int n=0;
    for (const auto& p : patterns) n+=p.type==D3D12_BARRIER_TYPE_TEXTURE && no_view_flags(p);
    return n;
}

// On failure the compiler prints the template argument: the 0-based line of patterns-8-19.inc.
template <int Index> struct rejected_pattern { static_assert(Index<0,"recorded Forza barrier pattern rejected (index = line of patterns-8-19.inc, 0-based)"); };
template <int Index> struct rejected_as_decaying { static_assert(Index<0,"view-less texture pattern rejected on a streaming texture"); };
template <int Index> struct superseded_count { static_assert(Index==5,"superseded pattern count changed"); };
}

static_assert(std::size(patterns)==259);
static_assert(count(0,0)==1 && count(1,0)==221 && count(1,3)==5 && count(2,0)==32);
[[maybe_unused]] constexpr rejected_pattern<first_rejected()> all_patterns_translated{};
// Five RT/DS aliasing activations (UNDEFINED + DISCARD) or deactivations (-> UNDEFINED, SYNC_NONE) logged as
// untracked in attempts 11-14; their tracked versions translate.
[[maybe_unused]] constexpr superseded_count<rejected_superseded()> superseded_patterns{};
static_assert(decaying_candidates()==41);
[[maybe_unused]] constexpr rejected_as_decaying<first_rejected_as_decaying()> all_patterns_translated_as_decaying{};
