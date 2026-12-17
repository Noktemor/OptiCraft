#pragma once
#include "world/lighting/Resolved_Sky_Proof.h"
#include "world/lighting/Light_DOD_Kernels.h"
#include "world/storage/Checkpoint_Integrity.h" // bundled XXH3

namespace Light_Live_Sky_Proof {
using namespace Resolved_Sky_Proof;
// Process-local, compact certificate of an already exactly matched disk stamp.
// Not serialized. Order and count are bound by the canonical dependency list;
// the owning chunk supplies its center. Same non-adversarial XXH3-128 scheme
// as the optical index. No heap allocation or voxel reads on revalidation.
inline Digest fingerprint(std::span<const Digest> optics) noexcept {
    const auto h=XXH3_128bits(optics.data(),optics.size_bytes());
    return {h.low64,h.high64};
}
template<class Lookup>
std::optional<Digest> collect(Position center,Lookup&& lookup) {
    const auto count=dependency_count(center);
    if(!count)return {};
    std::array<Digest,max_dependencies> scratch;
    for(size_t i=0;i<count;++i){
        auto value=lookup(key_at(center,i));
        if(!value)return {};
        scratch[i]=*value;
    }
    return fingerprint(std::span<const Digest>(scratch.data(),count));
}
// Only the verified target field is inspected. Uniform optical palettes
// require no block unpack; mixed fields gather once into a dense stream.
// A shaded transparent cell (including zero) is NOT saturated.
template<class Grid>
bool saturated(const Grid& blocks,std::span<const bool> transparent,const Levels& levels,
               std::span<const uint16_t> unpacked={},size_t valid_cells=std::tuple_size_v<Levels>) {
    if(!valid_cells||valid_cells>levels.size())return false;
    if(valid_cells!=levels.size()&&Light_DOD::uniform_level_difference(levels.data()+valid_cells,0,levels.size()-valid_cells))return false;
    if(blocks.any_used_block([&](uint16_t id){return id>=transparent.size();}))return false;
    const bool first=transparent[static_cast<uint16_t>(blocks.get(0,0,0))];
    if(!blocks.any_used_block([&](uint16_t id){return transparent[id]!=first;})){
        return Light_DOD::uniform_level_difference(levels.data(),first?15u:0u,valid_cells)==0;
    }
    // Reject a partially illuminated field before decoding the palette.
    if(Light_DOD::has_intermediate_sky(levels.data(),valid_cells))return false;
    static thread_local std::array<uint16_t,std::tuple_size_v<Levels>> flat;
    static thread_local Levels expected;
    if(unpacked.size()!=flat.size()){blocks.unpack(flat.data());unpacked=flat;}
    for(size_t i=0;i<valid_cells;++i)expected[i]=uint8_t(transparent[unpacked[i]]?15u:0u);
    return Light_DOD::optical_difference(expected.data(),levels.data(),valid_cells)==0;
}
inline size_t world_cells(Position center) noexcept {
    if(!valid(center))return 0;
    const int height=std::min(Config::chunk_height,Config::world_max_y-center[1]*Config::chunk_height+1);
    return size_t(height)*Config::chunk_size*Config::chunk_size;
}
inline Digest column_fingerprint(const Stamp& stamp) noexcept {
    std::array<Digest,Config::world_height_chunks> scratch;
    const auto count=column_dependency_count(stamp.center);
    for(size_t i=0;i<count;++i)scratch[i]=stamp.optics[column_index(i)];
    return fingerprint(std::span<const Digest>(scratch.data(),count));
}
template<class Lookup>
std::optional<Digest> collect_column(Position center,Lookup&& lookup) {
    const auto count=column_dependency_count(center);
    if(!count)return {};
    std::array<Digest,Config::world_height_chunks> scratch;
    for(size_t i=0;i<count;++i){
        auto value=lookup(column_key_at(center,i));
        if(!value)return {};
        scratch[i]=*value;
    }
    return fingerprint(std::span<const Digest>(scratch.data(),count));
}

}
