#pragma once
#include "world/generation/Gpu_Village_Sites.h"
#include "world/generation/Gpu_Village_Layout.h"
#include <cstdint>
#include <array>
#include <limits>
#include <span>
#include <type_traits>

// Stage164: direct GPU SSBO bridge from the already generated 32x32 FP32
// climate/terrain columns and 40x40 compact hydrology resolve to village
// site/layout sample responses. Lakes count as river-blocked sites, as in River_Network.
// The regional hydrology graph is STILL CPU-owned.
// Tiles are indexed by chunk coordinates and sorted (z,x); each owns exactly
// 1024 packed (terrain floor height, river-not-lake) pairs, no readback.
namespace Gpu_Village_Terrain_Bridge {
inline constexpr uint32_t tile_side=32, tile_pixels=1024, river_halo_side=40;
inline constexpr uint32_t max_tiles=4096, max_sites=Gpu_Village_Layout::max_sites;
inline constexpr int32_t missing_height=std::numeric_limits<int32_t>::min()+1;
inline constexpr uint32_t site_missing=1, layout_missing=2, source_invalid=4;
struct alignas(16) Tile {int32_t chunk_x,chunk_z;uint32_t slot,reserved;};
struct Sample {int32_t height,river;};
struct PackPush {uint32_t slot,atlas_capacity;};
struct SamplePush {uint32_t count,tile_count,atlas_capacity;};
struct Status {uint32_t flags;};
static_assert(sizeof(Tile)==16 && sizeof(Sample)==8 && sizeof(PackPush)==8 && sizeof(SamplePush)==12 && sizeof(Status)==4);
static_assert(std::is_trivially_copyable_v<Tile> && std::is_standard_layout_v<Tile>);
// Caller guarantees one reserved source tile per published chunk: 1024
// Terrain[64B] produced by worldgen_terrain.comp and 1600 ivec4[16B]
// produced by worldgen_river_column_resolve.comp, both same X/Z origin.
inline bool valid_tiles(std::span<const Tile> tiles,uint32_t atlas_capacity) noexcept {
    if(!atlas_capacity || atlas_capacity>max_tiles || tiles.size()>atlas_capacity) return false;
    std::array<uint64_t,max_tiles/64> seen{};
    for(size_t i=0;i<tiles.size();++i){
        const auto& t=tiles[i];
        if(t.slot>=atlas_capacity || t.reserved!=0 ||
           int64_t(t.chunk_x)*tile_side<-100000000 || int64_t(t.chunk_x)*tile_side+tile_side>100000000 ||
           int64_t(t.chunk_z)*tile_side<-100000000 || int64_t(t.chunk_z)*tile_side+tile_side>100000000) return false;
        if(i && (tiles[i-1].chunk_z>t.chunk_z ||
                 (tiles[i-1].chunk_z==t.chunk_z && tiles[i-1].chunk_x>=t.chunk_x)))return false;
        uint64_t& word=seen[t.slot/64];const uint64_t mask=1ull<<(t.slot%64);
        if(word&mask)return false;word|=mask;
    }
    return true;
}
inline bool valid_tiles(std::span<const Tile> tiles) noexcept {
    return valid_tiles(tiles,static_cast<uint32_t>(tiles.size()));
}
inline bool pack(uint32_t slot,uint32_t atlas_capacity,PackPush& push) noexcept {
    if(!atlas_capacity || atlas_capacity>max_tiles || slot>=atlas_capacity)return false;
    push={slot,atlas_capacity};return true;
}
inline bool sample(uint32_t count,uint32_t tile_count,uint32_t atlas_capacity,SamplePush& push) noexcept {
    if(!count || count>max_sites || !atlas_capacity || atlas_capacity>max_tiles || tile_count>atlas_capacity)return false;
    push={count,tile_count,atlas_capacity};return true;
}
inline bool sample(uint32_t count,uint32_t tile_count,SamplePush& push) noexcept {
    return sample(count,tile_count,tile_count,push);
}
// Buffer sizes: Tile[tile_count], Sample[atlas_capacity*1024],
// Stage162 Query[count*9]/Candidate[count]/Response[count*9],
// Stage161 Query[count*477]/Heights[count*477*5], Status[1].
// Stage165: metadata tile_count is active tile count; physical slots are
// sparse in atlas_capacity. Metadata must stay immutable for each queued
// GPU read and may only be reclaimed after the read submission completes.
// Clear Status.flags=0 before dispatch. Any flag means do NOT publish output;
// retry once missing tiles become resident. No fictitious height/river fallback.
// Pack per tile: vkCmdDispatch(16,1,1) and COMPUTE WRITE -> COMPUTE READ.
// Sites sampler: vkCmdDispatch(ceil(count*9/64),1,1), after query phase.
// Layout sampler: vkCmdDispatchIndirect(Stage163 layout query command),
// pushing count=max_sites; the indirect command supplies actual accepted Y.
// Barriers must cover layout queries, compact indirect writes and atlas reads.
}
