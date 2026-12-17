#pragma once
#include "world/chunks/Chunk.h"
#include "world/lighting/Local_Block_Light_Cache.h"

namespace Light_Cache_Reuse {
namespace Cache=Local_Block_Light_Cache;
// Exact optical equivalence, not a hash. Compare only the physical cells;
// palette slot numbers, unused IDs and metadata have no optical significance.
// A nonzero low nibble means changed emission, bit 4 changed transparency.
inline uint8_t difference(const Chunk_Block_Grid& a,const Chunk_Block_Grid& b,
                          std::span<const bool> transparent,std::span<const uint8_t> emission) {
    constexpr uint8_t invalid=0xff;
    auto optical=[&](Block_ID id)->uint8_t {
        if(id>=transparent.size()||id>=emission.size()||emission[id]>15)return invalid;
        return uint8_t((uint8_t(transparent[id])<<4)|emission[id]);
    };
    auto unknown=[&](Block_ID id){return optical(id)==invalid;};
    if(a.any_used_block(unknown)||b.any_used_block(unknown))return invalid;
    if(a.same_palette_field(b))return 0;
    // Homogeneous optical palettes are a constant-time shortcut even if the
    // underlying block IDs vary (stone/dirt, different non-emitting solids).
    const auto first=optical(static_cast<Block_ID>(a.get(0,0,0)));
    const auto other=[&](Block_ID id){return optical(id)!=first;};
    if(!a.any_used_block(other)&&!b.any_used_block(other))return 0;
    constexpr size_t n=Config::chunk_size;
    std::array<Block_ID,n> ai{},bi{};
    std::array<uint8_t,n> ao{},bo{};
    uint8_t diff=0;
    for(int y=0;y<Config::chunk_height;++y)for(int z=0;z<Config::chunk_size;++z){
        a.unpack_row(y,z,ai.data());b.unpack_row(y,z,bi.data());
        if(ai==bi)continue;
        for(size_t x=0;x<n;++x){ao[x]=optical(ai[x]);bo[x]=optical(bi[x]);}
        diff|=Light_DOD::optical_difference(ao.data(),bo.data(),n);
        if((diff&16u)&&(diff&15u))return diff;
    }
    return diff;
}
struct Result {Cache::Snapshot sky, local;};
// Both snapshots must originate from the same chunk coordinate, in the same
// region. Caller supplies a CRC-checked old record and immutable staged blocks.
inline Result reuse(const Chunk_Block_Grid& old,const Chunk_Block_Grid& current,
                    std::span<const bool> transparent,std::span<const uint8_t> emission) {
    Result result;
    const auto& bytes=old.initial_sky_cache();
    if(!bytes)return result;
    Cache::Parts parts{};
    const bool local=Cache::split(*bytes,parts);
    const std::span<const uint8_t> sky=local?parts.sky:
        (Initial_Sky_Cache::has_magic(*bytes)?std::span<const uint8_t>(*bytes):std::span<const uint8_t>{});
    if(!local&&sky.empty())return result;
    const auto delta=difference(old,current,transparent,emission);
    if(!(delta&16u)&&!sky.empty())
        result.sky=Initial_Sky_Cache::rebind(sky,old.palette(),current.palette(),transparent);
    if(local&&delta==0){
        static thread_local Cache::Levels levels;
        if(Cache::restore_local(parts,old.palette(),transparent,emission,levels)){
            const bool same_sky=parts.sky.empty()? !result.sky : result.sky&&
                std::ranges::equal(parts.sky,*result.sky);
            if(same_sky&&old.palette()==current.palette())result.local=bytes;
            else result.local=Cache::encode_local(result.sky,current.palette(),transparent,emission,levels);
        }
    }
    return result;
}
}
