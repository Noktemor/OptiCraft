#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

// Stage181: independently finalized CPU reference, packed in the same ABI as
// OverlaySnapshot. This is NOT the unmodified GPU source chunk. The caller
// must run the CPU generator / CPU village placement for the exact world and
// chunk before constructing this reference, and must discard it on an edit.
namespace Gpu_Village_Parity_Reference {
inline constexpr size_t voxels=32u*32u*32u;
inline constexpr size_t blockWords=voxels/2;
inline constexpr size_t metaWords=voxels/4;
inline constexpr size_t words=blockWords+metaWords;
using Packed=std::array<uint32_t,words>;
struct ChunkKey {int32_t x=0,y=0,z=0; bool operator==(const ChunkKey&)const=default;};
// A transient world generation signature, NOT a persistent save-file ID.
// It must be stamped on the GPU source at original worldgen completion.
constexpr uint64_t world_token(uint32_t seed,uint32_t epoch,uint32_t dimension)noexcept {
    uint64_t v=0xcbf29ce484222325ull;
    for(uint32_t word:std::array<uint32_t,3>{seed,epoch,dimension}){
        v^=word;v*=0x100000001b3ull;
    }
    return v?v:1;
}
struct Reference {
    ChunkKey chunk{};
    uint64_t sourceTicket=0;
    uint64_t worldEpoch=0;
    Packed packed{};
    // An independently finalized CPU reference must not be confused with a
    // same-bytes copy of the GPU input. The construction site certifies this.
    bool cpuFinalized=false;
    bool validFor(ChunkKey key,uint64_t ticket,uint64_t epoch)const noexcept {
        return cpuFinalized && sourceTicket!=0 && sourceTicket==ticket &&
               worldEpoch!=0 && worldEpoch==epoch && chunk==key;
    }
};
// Pack exactly two 16-bit IDs and four 8-bit metadata values per little-endian
// 32-bit storage word. No palette index, light or alpha channel is included.
inline bool pack(std::span<const uint16_t> ids,std::span<const uint8_t> meta,Packed& out)noexcept {
    if(ids.size()!=voxels||meta.size()!=voxels)return false;
    for(size_t i=0;i<blockWords;++i)
        out[i]=uint32_t(ids[2*i])|(uint32_t(ids[2*i+1])<<16u);
    for(size_t i=0;i<metaWords;++i)
        out[blockWords+i]=uint32_t(meta[4*i])|(uint32_t(meta[4*i+1])<<8u)|
                          (uint32_t(meta[4*i+2])<<16u)|(uint32_t(meta[4*i+3])<<24u);
    return true;
}
inline bool pack(std::span<const uint16_t> ids,std::span<const uint8_t> meta,
                 Reference& result)noexcept {return pack(ids,meta,result.packed);}
}
