#pragma once
#include "world/generation/Ridge_Height_Ticket.h"
#include <algorithm>
#include <memory>
namespace Worldgen_Ridge {
struct Height_Proof_Stats{size_t reused=0,recomputed=0;};
// Each source must already be completely CPU-verified. On a cache miss,
// compute exactly the missing contiguous intervals. No GPU value is trusted
// merely because its ticket, position or surrounding points matched.
template<class Sample>
bool verifyHeightCandidate(const Height_Result& candidate,
    std::span<const std::shared_ptr<const Height_Result>> trusted,Sample&& sample,Height_Proof_Stats& stats){
    const auto& t=candidate.request;
    if(!t.valid()||t.width>193||t.height>193||candidate.heights.size()!=size_t(t.width)*t.height)return false;
    struct Region{const Height_Result* source;int x0,x1,z0,z1,sx,sz;};
    std::array<Region,4> overlap{};size_t used=0;
    for(const auto& p:trusted){
        if(!p||used==overlap.size())continue;
        const auto& s=p->request;
        if(!s.valid()||s.worldEpoch!=t.worldEpoch||s.seeds!=t.seeds||s.step!=t.step||s.minY!=t.minY||s.maxY!=t.maxY||
           p->heights.size()!=size_t(s.width)*s.height)continue;
        const int dx=s.x-t.x,dz=s.z-t.z;
        if(dx%t.step||dz%t.step)continue;
        const int sx=dx/t.step,sz=dz/t.step,x0=std::max(0,sx),z0=std::max(0,sz),
                  x1=std::min(t.width,sx+s.width),z1=std::min(t.height,sz+s.height);
        if(x0<x1&&z0<z1)overlap[used++]={p.get(),x0,x1,z0,z1,sx,sz};
    }
    std::array<double,193> reference{};
    for(int z=0;z<t.height;++z){
        const auto* actual=candidate.heights.data()+size_t(z)*t.width;
        for(int x=0;x<t.width;){
            const Region* hit=nullptr;int next=t.width;
            for(size_t i=0;i<used;++i){
                const auto& r=overlap[i];
                if(z<r.z0||z>=r.z1||x>=r.x1)continue;
                if(x<r.x0){next=std::min(next,r.x0);continue;}
                if(!hit||r.x1>hit->x1)hit=&r;
            }
            if(hit){
                const auto* known=hit->source->heights.data()+size_t(z-hit->sz)*hit->source->request.width+size_t(x-hit->sx);
                const size_t count=hit->x1-x;
                if(!std::equal(actual+x,actual+x+count,known))return false;
                stats.reused+=count;x=hit->x1;
            }else{
                const size_t count=next-x;
                auto row=std::span<double>(reference).first(count);
                if(!sample(t.x+x*t.step,t.z+z*t.step,t.step,row))return false;
                for(size_t i=0;i<count;++i)if(row[i]!=actual[x+i])return false;
                stats.recomputed+=count;x=next;
            }
        }
    }
    return true;
}
}
