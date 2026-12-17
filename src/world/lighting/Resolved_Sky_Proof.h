#pragma once
#include "world/lighting/Resolved_Light_Proof.h"
#include <algorithm>
#include <vector>

namespace Resolved_Sky_Proof {
using Position=Resolved_Light_Proof::D::Position;
using Digest=Resolved_Light_Proof::Digest;
using Levels=Resolved_Light_Proof::Levels;
inline constexpr size_t max_dependencies=9*Config::world_height_chunks;
inline int first_y(Position p) noexcept {return std::max(Config::world_min_chunk_y,p[1]-1);}
inline bool valid(Position p) noexcept {
    return p[1]>=Config::world_min_chunk_y&&p[1]<=Config::world_max_chunk_y&&
        p[0]>INT32_MIN&&p[0]<INT32_MAX&&p[2]>INT32_MIN&&p[2]<INT32_MAX;
}
inline size_t dependency_count(Position p) noexcept {
    return valid(p)?size_t(Config::world_max_chunk_y-first_y(p)+1)*9:0;
}
// Canonical top-to-bottom, Z then X. Coordinates remain in chunk space.
inline Position key_at(Position p,size_t i) noexcept {
    return {p[0]+int(i%3)-1,Config::world_max_chunk_y-int(i/9),p[2]+int(i%9/3)-1};
}
struct Stamp {Position center{};std::vector<Digest> optics;bool operator==(const Stamp&)const=default;};
// A saturated field has 15 in every transparent cell and 0 in every
// opaque cell. Such a field is independent of lateral/ lower geometry.
// This flag is derived on the worker from verified levels and target optics,
// never persisted or accepted from an unvalidated disk payload.
struct Candidate { Stamp stamp; Levels levels; bool column_only=false; };
struct Live_Proof {
    Digest digest{};
    bool column_only=false;
    bool operator==(const Live_Proof&) const=default;
};
inline size_t column_dependency_count(Position center) noexcept {
    return valid(center)?size_t(Config::world_max_chunk_y-center[1]+1):0;
}
inline size_t column_index(size_t i) noexcept {return i*9+4;}
inline Position column_key_at(Position center,size_t i) noexcept {
    return key_at(center,column_index(i));
}
template<class Lookup>
bool matches_column(const Stamp& stamp,Position center,Lookup&& lookup) {
    const auto count=column_dependency_count(center);
    if(!count||stamp.center!=center||stamp.optics.size()!=dependency_count(center))return false;
    for(size_t i=0;i<count;++i){
        const auto j=column_index(i);
        if(!lookup(key_at(center,j),stamp.optics[j]))return false;
    }
    return true;
}
// A layer wholly above the 14-cell propagation halo contributes only its roof.
// Lower/adjacent missing geometry cannot be substituted by a height map.
inline bool roof_only(Position center, Position p) noexcept {
    return p[1]>center[1]+1;
}
// Unknown dependencies must always reject the proof.
template<class Lookup>
bool matches(const Stamp& stamp,Position center,Lookup&& lookup) {
    const auto count=dependency_count(center);
    if(!count||stamp.center!=center||stamp.optics.size()!=count)return false;
    for(size_t i=0;i<count;++i)
        if(!lookup(key_at(center,i),stamp.optics[i]))return false;
    return true;
}
}
