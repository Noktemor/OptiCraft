#pragma once
#include "world/chunks/Orgasm_Far_Horizon.h"
namespace OptiCraft::Vulkan {
// A cheaper pending mesh may present the new complete overview while a
// finer image of exactly that immutable source replaces it. Never publish
// an intermediate over an already displayed image of the same overview.
inline bool far_intermediate_mesh_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_INTERMEDIATE_MESH");return !v||v[0]!='0';
    }();return enabled;
}
inline const Chunk_Residency::Far_Horizon_Frame* far_mesh_coarse_identity(
        const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& frame)noexcept{
    return frame?(frame->coarseSource?frame->coarseSource.get():frame.get()):nullptr;
}
inline bool far_intermediate_mesh_eligible(
        const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& pending,
        const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& target,
        const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& prepared)noexcept{
    if(!pending||!target||!prepared||pending==target||!target->refined||
       !target->requestedSamples||pending->requestedSamples>=target->requestedSamples||
       pending->coveredColumns!=Chunk_Residency::far_horizon_side*Chunk_Residency::far_horizon_side||
       pending->coveredColumns!=target->coveredColumns||
       pending->centerX!=target->centerX||pending->centerZ!=target->centerZ)return false;
    const auto identity=far_mesh_coarse_identity(target);
    return identity&&far_mesh_coarse_identity(pending)==identity&&far_mesh_coarse_identity(prepared)!=identity;
}
// Never starve the finer request on an unusually slow intermediate worker.
// The deadline belongs to the original job and is not extended by a new target.
inline bool far_intermediate_mesh_grace(std::chrono::steady_clock::time_point& deadline,
        std::chrono::steady_clock::time_point now)noexcept{
    if(deadline==std::chrono::steady_clock::time_point{})deadline=now+std::chrono::milliseconds(100);
    return now<deadline;
}

}
