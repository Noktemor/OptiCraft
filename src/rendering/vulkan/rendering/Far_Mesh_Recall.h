#pragma once
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <tuple>
namespace OptiCraft::Vulkan {
using Chunk_Residency::Far_Horizon_Frame;
inline bool far_mesh_recall_family(const Far_Horizon_Frame& a,const Far_Horizon_Frame& b)noexcept{
    return a.refined&&b.refined&&a.coarseSource&&a.coarseSource==b.coarseSource&&
        a.centerX==b.centerX&&a.centerZ==b.centerZ&&a.detailCenterX==b.detailCenterX&&a.detailCenterZ==b.detailCenterZ&&
        a.requestedSamples>=96000&&a.requestedSamples<160000&&a.requestedSamples==b.requestedSamples&&
        a.detailViewOctant>=0&&b.detailViewOctant>=0;
}
// Equality is deliberately exact and conservative. Statistics/history are
// not mesh inputs. Optional structures must retain immutable identity.
// No probabilistic hash is sufficient to bind old geometry.
inline bool far_mesh_recall_equal(const Far_Horizon_Frame& a,const Far_Horizon_Frame& b)noexcept{
    if(!far_mesh_recall_family(a,b)||a.detailViewOctant!=b.detailViewOctant||
       a.sea!=b.sea||a.waterId!=b.waterId||a.fine!=b.fine||a.middleDetail!=b.middleDetail||a.outerDetail!=b.outerDetail||
       a.refinementHydrology!=b.refinementHydrology||a.coveredColumns!=b.coveredColumns||
       a.sky!=b.sky||a.settlements!=b.settlements||a.entranceMaterial!=b.entranceMaterial||
       a.entranceFloor!=b.entranceFloor||a.entranceTiles!=b.entranceTiles||
       a.cells.size()!=b.cells.size()||a.fineSamples.size()!=b.fineSamples.size()||a.trees.size()!=b.trees.size())return false;
    for(size_t i=0;i<a.cells.size();++i){
        const auto key=[](const auto& c){return std::tie(c.x,c.z,c.w,c.d,c.top,c.terrain,c.material,c.water,
            c.detailN,c.fineOffset,c.detailHeight,c.detailMaterial,c.firstTree,c.treeCount,c.reliefDetail,c.shoreDetail,c.materialDetail);};
        if(key(a.cells[i])!=key(b.cells[i]))return false;
    }
    for(size_t i=0;i<a.fineSamples.size();++i){
        const auto &x=a.fineSamples[i],&y=b.fineSamples[i];if(x.height!=y.height||x.material!=y.material)return false;
    }
    for(size_t i=0;i<a.trees.size();++i){
        const auto &x=a.trees[i],&y=b.trees[i];
        if(std::tie(x.x,x.y,x.z,x.species,x.variant)!=std::tie(y.x,y.y,y.z,y.species,y.variant))return false;
    }
    return true;
}
}
