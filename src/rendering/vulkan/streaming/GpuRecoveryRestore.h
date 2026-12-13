#pragma once
#include "rendering/vulkan/streaming/GpuRecoveryWords.h"
#include "world/storage/Region_File.h"
#include "world/blocks/Block_Types.h"
#include <memory>
namespace OptiCraft::Vulkan {
// Worker only: exact block/metadata upload data without constructing Chunk.
inline std::unique_ptr<GpuRecoveryWords> readGpuRecoverySnapshot(Region_File& region,const Region_File::Key& key) {
    Chunk_Block_Grid grid;
    if(!region.read_recovery_snapshot(key,grid))return {};
    const auto& registry=Block_Registry::get_instance();
    for(auto id:grid.palette())if(id!=Block_ID(Block_Types::Air)&&!registry.is_known(id)){
        region.invalidate_recovery_snapshot(key);return {};
    }
    auto result=std::make_unique<GpuRecoveryWords>();
    std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
    grid.unpack(flat.data());
    for(size_t i=0;i<result->blocks.size();++i)
        result->blocks[i]=uint32_t(flat[2*i])|(uint32_t(flat[2*i+1])<<16);
    result->metadata.fill(0);
    for(const auto word:grid.packed_meta_entries()){
        const auto index=Chunk_MetaWord::index(word);
        if(index>=Chunk_Block_Grid::voxel_count){region.invalidate_recovery_snapshot(key);return {};}
        const auto shift=(index%4)*8;
        result->metadata[index/4]=(result->metadata[index/4]&~(255u<<shift))|
            (uint32_t(Chunk_MetaWord::value(word))<<shift);
    }
    return result;
}
}
