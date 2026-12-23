#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <tuple>

namespace Chunk_Residency {
// Runs under the existing generation queue mutex on the world owner.
// All callbacks are bounded memory operations; no storage queries here.
// In-progress region calculations retain their existing ticket. Only the
// waiting descriptors and unstarted region jobs are rescored/cancelled.
template<class Waiting,class Prep,class Visible,class Score,class Cancel>
void reprioritize_regions(Waiting& waiting,Prep& prep,uint64_t epoch,int center_y,
                          Visible visible,Score score,Cancel cancel) {
    for(auto it=waiting.begin();it!=waiting.end();){
        auto& columns=it->second;
        for(auto& col:columns){
            std::erase_if(col.chunks,[&](const auto& job){
                if(job.generation_id!=epoch)return true; // never clear a new epoch's marker
                const auto p=job.position;
                if(visible(p))return false;
                cancel(job);
                return true;
            });
            col.priority=std::numeric_limits<int>::max();
            for(auto& job:col.chunks){
                const auto p=job.position;
                job.priority=visual_priority(score(p.x,p.y,p.z),job.visual_priority);
                col.priority=std::min(col.priority,job.priority);
            }
        }
        std::erase_if(columns,[](const auto& col){return col.chunks.empty();});
        if(columns.empty()){it=waiting.erase(it);continue;}
        std::sort(columns.begin(),columns.end(),[](const auto& a,const auto& b){
            return std::tie(a.priority,a.chunk_x,a.chunk_z)<std::tie(b.priority,b.chunk_x,b.chunk_z);
        });
        ++it;
    }
    for(auto& job:prep){
        if(job.generation_id!=epoch)continue;
        if constexpr(requires{job.speculative;})if(job.speculative)continue;
        const auto p=waiting.find(job.region_key);
        // A demanded region inherits the earliest surviving consumer's deadline.
        job.priority=p==waiting.end()?score(job.chunk_x,center_y,job.chunk_z):p->second.front().priority;
    }
    std::sort(prep.begin(),prep.end(),[](const auto& a,const auto& b){
        return std::tie(a.priority,a.region_key,a.attempt,a.parts_mask)<
               std::tie(b.priority,b.region_key,b.attempt,b.parts_mask);
    });
}

// A new urgent consumer can arrive between periodic rescore passes.
template<class Prep>
void boost_region(Prep& prep,int64_t key,uint64_t epoch,uint64_t attempt,int priority){
    bool changed=false;
    for(auto& job:prep)if(job.region_key==key&&job.generation_id==epoch&&job.attempt==attempt&&priority<job.priority){
        job.priority=priority;changed=true;
    }
    if(changed)std::sort(prep.begin(),prep.end(),[](const auto& a,const auto& b){
        return std::tie(a.priority,a.region_key,a.attempt,a.parts_mask)<
               std::tie(b.priority,b.region_key,b.attempt,b.parts_mask);
    });
}
}
