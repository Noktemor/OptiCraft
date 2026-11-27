#pragma once

#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <cstdint>

// Stage 195: conservative, allocation-free source-revision invalidation.
// This guards the ENTIRE asynchronous village probe, not only the final
// source claim. A neighbour's voxels or an upper sky occluder can change
// while a CPU oracle or Vulkan fence is still in flight without changing the
// source's claim/ticket. Such a result cannot be published or certified.
namespace Gpu_Village_Source_Validity {
using Gpu_Village_Parity_Reference::ChunkKey;

enum class Impact : uint8_t { None, VoxelsInHalo, UpperSkyColumn, MissedBatch };

// This intentionally over-invalidates: a rejected probe is safe and may be
// retried, whereas accepting a stale parity certificate could corrupt a world.
template<class WorldKey>
constexpr Impact changed(ChunkKey source,int32_t dimension,const WorldKey& event,
                         bool hasSky) noexcept {
    if(event.dimension!=dimension)return Impact::None;
    const int64_t dx=int64_t(event.x)-source.x;
    const int64_t dy=int64_t(event.y)-source.y;
    const int64_t dz=int64_t(event.z)-source.z;
    if(dx < -1 || dx > 1 || dz < -1 || dz > 1)return Impact::None;
    if(dy >= -1 && dy <= 1)return Impact::VoxelsInHalo;
    if(hasSky && dy>1)return Impact::UpperSkyColumn;
    return Impact::None;
}

// Works on StreamBatch without including Vulkan headers. Only committed
// voxel changes are relevant: a light-only upload does not change the
// source's IDs/metadata, whereas release/reuse always invalidates the lease.
template<class StreamBatch>
constexpr Impact observe(const StreamBatch& batch,uint64_t lastSerial,
                         ChunkKey source,int32_t dimension,bool hasSky) noexcept {
    const uint64_t serial=batch.streamRecordSerial;
    if(!serial || (lastSerial && serial!=lastSerial && serial!=lastSerial+1))
        return Impact::MissedBatch;
    if(lastSerial && serial==lastSerial)return Impact::None;
    for(const auto& release:batch.releases){
        const auto result=changed(source,dimension,release.key,hasSky);
        if(result!=Impact::None)return result;
    }
    for(const auto& upload:batch.uploads){
        if(!upload.uploadVoxels || upload.packet.lightOnly)continue;
        const auto result=changed(source,dimension,upload.packet.position,hasSky);
        if(result!=Impact::None)return result;
    }
    return Impact::None;
}
} // namespace Gpu_Village_Source_Validity
