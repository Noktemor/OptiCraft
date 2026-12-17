#pragma once
#include "world/lighting/Block_Light_Dependency_Stamp.h"
#include <optional>
#include <algorithm>
#include <span>

// Immutable worker -> world-owner handoff. Only optical cells, not light
// or metadata, determine the proof. A missing resident is NOT disk proof.
namespace Resolved_Light_Proof {
namespace D=Block_Light_Dependency;
using Digest=std::array<uint64_t,2>;
// Reserved optical stamp for a confirmed hole in the dimension index.
// No propagation vertices or opaque roof. A real chunk (including air)
// must never match this dependency. Unknown/unreadable is a cache miss.
inline constexpr Digest no_record{0x4f5043524e4f4e45ull,0x5350415253450001ull};
inline constexpr size_t count=D::count+1;
using Levels=std::array<uint8_t,size_t(Config::chunk_size)*Config::chunk_size*Config::chunk_height>;
struct Stamp {
    D::Position center{};
    std::array<Digest,count> optics{};
    bool operator==(const Stamp&)const=default;
};
// The zero flag is derived on the worker from the decoded field. Removing
// vertices/sources from a nonnegative max-light propagation graph cannot
// increase any level, so a zero complete field stays zero in a subset.
inline bool is_zero_field(const Levels& levels) noexcept {
    uint8_t any=0;
    for(auto level:levels)any|=level;
    return any==0;
}
static_assert(count<=32);
inline uint32_t safe_absent_mask(const Stamp& stamp,const Levels& levels,const Digest& opaque_zero) noexcept {
    // Bit 0 belongs to the target, which is never allowed to be absent.
    const bool zero=is_zero_field(levels);
    uint32_t mask=0;
    for(size_t i=1;i<count;++i)
        if(zero||stamp.optics[i]==opaque_zero)mask|=uint32_t{1}<<i;
    return mask;
}
struct Candidate { Stamp stamp; Levels levels; uint32_t safe_absent=0; };
// If the exact local contribution already equals the complete saved field,
// deleting ANY subset of halo vertices cannot change the target: the local
// solution is a lower bound and the complete solution is an upper bound.
// The caller must have restored/solved the local field from the same target.
// Never use this to excuse a resident neighbour whose optics have changed.
inline bool allow_absent_if_local_matches(Candidate& candidate,std::span<const uint8_t> local) noexcept {
    if(local.size()!=candidate.levels.size()||
        !std::equal(local.begin(),local.end(),candidate.levels.begin()))return false;
    candidate.safe_absent=(uint32_t{1}<<count)-2u;
    return true;
}
// Owner-only predicate checks each expected optical digest. It may admit an
// absent neighbour only if removing it is proven not to affect the field.
template<class Lookup>
bool matches(const Stamp& stamp,D::Position center,Lookup&& lookup) {
    if(stamp.center!=center)return false;
    std::array<D::Position,D::count> neighbours;
    if(!D::neighbours(center,neighbours))return false;
    for(size_t i=0;i<count;++i){
        if(!lookup(i?neighbours[i-1]:center,stamp.optics[i],i))return false;
    }
    return true;
}
}
