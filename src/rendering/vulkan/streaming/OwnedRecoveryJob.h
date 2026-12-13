#pragma once
#include "rendering/vulkan/streaming/GpuRecoveryWords.h"
#include "world/storage/Region_File.h"
#include "world/blocks/Block_Types.h"
#include <memory>
namespace OptiCraft::Vulkan {
// Temporary payloads only; no per-resident CPU shadow.
struct OwnedRecoveryJob {
    std::shared_ptr<Region_File> region;
    Region_File::Key key{};
    GpuRecoveryWords words;
    static bool decode(const OwnedRecoveryJob& job, Chunk_Block_Grid& grid){
        if(!job.region)return false;
        constexpr size_t n=Chunk_Block_Grid::voxel_count;
        static_assert(n==32768);
        std::array<Block_ID,n> flat;
        for(size_t i=0;i<n;++i)flat[i]=Block_ID(job.words.blocks[i/2]>>((i&1u)*16u));
        grid.assign_flat(flat.data());
        const auto& registry=Block_Registry::get_instance();
        for(auto id:grid.palette())if(id!=Block_ID(Block_Types::Air)&&!registry.is_known(id))return false;
        for(size_t i=0;i<n;++i){const auto v=uint8_t(job.words.metadata[i/4]>>((i&3u)*8u));if(v)grid.set_meta_by_index(uint32_t(i),v);}
        return true;
    }
    static bool write(const OwnedRecoveryJob& job){
        Chunk_Block_Grid grid;
        if(!decode(job,grid))return false;
        // Single write includes index flush. No publication on failed sync.
        return job.region->write_recovery_batch({job.key},{&grid});
    }
};
struct OwnedRecoveryBatch {
    static constexpr size_t capacity=2;
    std::array<std::shared_ptr<const OwnedRecoveryJob>,capacity> jobs{};
    size_t count=0;
    static bool write(const OwnedRecoveryBatch& batch){
        if(!batch.count || batch.count>capacity || !batch.jobs[0] || !batch.jobs[0]->region)return false;
        auto region=batch.jobs[0]->region;
        std::array<Chunk_Block_Grid,capacity> grids;
        std::vector<Region_File::Key> keys;keys.reserve(batch.count);
        std::vector<const Chunk_Block_Grid*> blocks;blocks.reserve(batch.count);
        // Validate the entire batch before touching the disk.
        for(size_t i=0;i<batch.count;++i){
            const auto& job=batch.jobs[i];
            if(!job || job->region!=region || !OwnedRecoveryJob::decode(*job,grids[i]))return false;
            for(const auto& key:keys)if(key==job->key)return false;
            keys.push_back(job->key);blocks.push_back(&grids[i]);
        }
        return region->write_recovery_batch(keys,blocks);
    }
};
}
