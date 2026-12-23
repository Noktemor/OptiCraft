#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"

// ORGASM — Opportunistic Residency, Generation and Asynchronous Streaming Model.
// A window diff changes discovery only. The owner still arbitrates every claim.
namespace Chunk_Residency {
struct Square {
    int x,z,r;
    bool contains(int cx,int cz) const noexcept {
        return std::abs(std::int64_t(cx)-x)<=r && std::abs(std::int64_t(cz)-z)<=r;
    }
    // Emit new square minus old square as disjoint strips, including diagonals.
    template<class F> void entering(Square old,F visit) const {
        const auto rect=[&](int l,int h,int b,int t){
            for(int i=l;i<=h;++i)for(int j=b;j<=t;++j)visit(i,j);
        };
        const int l=x-r,h=x+r,b=z-r,t=z+r;
        const int a=std::max(l,old.x-old.r),c=std::min(h,old.x+old.r);
        const int d=std::max(b,old.z-old.r),e=std::min(t,old.z+old.r);
        if(a>c||d>e){rect(l,h,b,t);return;}
        rect(l,a-1,b,t);rect(c+1,h,b,t);
        rect(a,c,b,d-1);rect(a,c,e+1,t);
    }
};

// Mask of world sections in a clipped inclusive vertical interval.
constexpr Mask levels(int lo,int hi) noexcept {
    Mask result=0;
    for(int y=std::max(lo,Config::world_min_chunk_y);y<=std::min(hi,Config::world_max_chunk_y);++y)
        result|=layer(y);
    return result;
}

// Merge retained requests and new discovery before partitioning into priority
// groups. Discover only the entered horizontal strips and vertical slabs,
// except a column entering the CPU guard, which must be reconsidered in full.
// A finite dimension can additionally change eligibility of a few near layers:
// rediscover just these layers even when they stay within both windows.
template<class Score,class Discover>
void carry(std::vector<Column>& cols,std::size_t cursor,Square next,Square old,
           Square oldGuard,Square newGuard,Mask oldLevels,Mask newLevels,Mask reclassify,
           Score score,Discover discover,const Forecast* forecast=nullptr,int centerY=0){
    constexpr int side=Config::render_distance_max*2+1;
    static_assert(side*side<65535);
    std::array<std::uint16_t,side*side> where{};
    std::size_t n=0;
    const auto slotFor=[&](int x,int z)->std::uint16_t& {
        return where[(x-next.x+next.r)*(2*next.r+1)+(z-next.z+next.r)];
    };
    // Compact the old suffix in place; its write cursor never overtakes read.
    for(std::size_t i=cursor;i<cols.size();++i){
        auto c=cols[i];
        c.pending &= newLevels&~reclassify;
        if(!c.pending||!next.contains(c.chunk_x,c.chunk_z) ||
           (newGuard.contains(c.chunk_x,c.chunk_z)&&!oldGuard.contains(c.chunk_x,c.chunk_z)))continue;
        auto& slot=slotFor(c.chunk_x,c.chunk_z);
        if(slot)cols[slot-1].pending|=c.pending;
        else {cols[n++]=c;slot=static_cast<std::uint16_t>(n);}
    }
    cols.resize(n);
    const auto add=[&](int x,int z,Mask candidates){
        if(!candidates)return;
        const Mask pending=discover(x,z,candidates);
        if(!pending)return;
        auto& slot=slotFor(x,z);
        if(slot)cols[slot-1].pending|=pending;
        else {cols.push_back({pending,x,z,0});slot=static_cast<std::uint16_t>(cols.size());}
    };
    next.entering(old,[&](int x,int z){add(x,z,newLevels);});
    newGuard.entering(oldGuard,[&](int x,int z){
        if(old.contains(x,z))add(x,z,newLevels);
    });
    const Mask entered=newLevels&(~oldLevels|reclassify);
    if(entered){
        const int xmin=std::max(next.x-next.r,old.x-old.r),xmax=std::min(next.x+next.r,old.x+old.r);
        const int zmin=std::max(next.z-next.r,old.z-old.r),zmax=std::min(next.z+next.r,old.z+old.r);
        for(int x=xmin;x<=xmax;++x)for(int z=zmin;z<=zmax;++z)
            if(!(newGuard.contains(x,z)&&!oldGuard.contains(x,z)))add(x,z,entered);
    }
    n=cols.size();
    for(std::size_t i=0;i<n;++i){
        const auto c=cols[i];
        if(forecast && forecast->outside(c.chunk_x-next.x,c.chunk_z-next.z)){
            cols[i].priority=score(c.chunk_x,nearest(c.pending,centerY),c.chunk_z);
            continue;
        }
        bool firstGroup=true;
        partition(c.chunk_x,c.chunk_z,c.pending,[&](int y){return score(c.chunk_x,y,c.chunk_z);},
            [&](Column group){
                if(firstGroup){cols[i]=group;firstGroup=false;}
                else cols.push_back(group);
            });
    }
}

// Test the time budget between complete transactions. Never interrupt an arrival.
struct ArrivalBudget {
    static constexpr std::size_t limit=24;
    static constexpr double milliseconds=1.25;
    static constexpr bool allow(std::size_t processed,double elapsed) noexcept {
        return processed<limit && (!processed || elapsed<milliseconds);
    }
};
}
