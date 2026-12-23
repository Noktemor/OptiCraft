#pragma once
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>
#include <stop_token>
#include <unordered_map>
#include <vector>

namespace Chunk_Residency {
struct Far_Sky_Interval {int16_t low=0,high=-1;};
struct Far_Sky_Footprint {int x=0,z=0;uint16_t w=0,d=0;uint32_t first=0;uint8_t count=0;};
struct Far_Sky_Tile_Record {
    int x=0,z=0,left=0,near=0,right=0,far=0;
    uint32_t first=0,count=0;
    uint16_t step=0,samples=0;
};
struct Far_Sky_Frame {
    std::vector<Far_Sky_Footprint> footprints;
    std::vector<Far_Sky_Interval> ranges;
    std::vector<Far_Sky_Tile_Record> tiles;
    uint32_t samples=0,coarsenedTiles=0,reusedSamples=0,reusedTiles=0;
    bool truncated=false;
};
inline bool far_sky_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SKY");return !v||v[0]!='0';}();
    return enabled;
}
inline bool far_sky_base_reuse_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SKY_BASE_REUSE");return !v||v[0]!='0';}();
    return enabled;
}
inline int far_sky_floor_div(int value,int divisor)noexcept{
    const int q=value/divisor;return q-(value%divisor<0);
}
inline uint64_t far_sky_key(int x,int z)noexcept{
    return (uint64_t(uint32_t(x))<<32)|uint32_t(z);
}
// Candidate anchors are the exact generator's accepted lattice anchors. The
// visual sampling grid is deliberately independent of gameplay storage and
// samples only tiles that could intersect an island's 430-block support.
template<class Column>
std::shared_ptr<const Far_Sky_Frame> build_far_sky(int cx,int cz,int halfColumns,
        std::span<const std::array<int,2>> anchors,Column column,std::stop_token stop={},std::shared_ptr<const Far_Sky_Frame> previous={}){
    constexpr int tile=256,reach=430,maxSamples=32768;
    constexpr int chunk=Config::chunk_size;
    const int mx=cx*chunk,mz=cz*chunk,minX=mx-halfColumns*chunk,minZ=mz-halfColumns*chunk,
              maxX=mx+halfColumns*chunk,maxZ=mz+halfColumns*chunk;
    const int ox=far_sky_floor_div(minX,tile),oz=far_sky_floor_div(minZ,tile),
              nx=far_sky_floor_div(maxX-1,tile)-ox+1,nz=far_sky_floor_div(maxZ-1,tile)-oz+1;
    auto frame=std::make_shared<Far_Sky_Frame>();
    if(nx<=0||nz<=0)return frame;
    std::vector<uint8_t> candidates(size_t(nx)*nz);
    for(const auto& a:anchors){
        if(stop.stop_requested())return {};
        const int x0=std::max(0,far_sky_floor_div(a[0]-reach,tile)-ox),
                  x1=std::min(nx-1,far_sky_floor_div(a[0]+reach,tile)-ox),
                  z0=std::max(0,far_sky_floor_div(a[1]-reach,tile)-oz),
                  z1=std::min(nz-1,far_sky_floor_div(a[1]+reach,tile)-oz);
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)candidates[size_t(z)*nx+x]=1;
    }
    struct Tile{int x,z,distance,step;};
    std::vector<Tile> order;
    for(int z=0;z<nz;++z)for(int x=0;x<nx;++x)if(candidates[size_t(z)*nx+x]){
        const int wx=(x+ox)*tile,wz=(z+oz)*tile;
        const int dx=mx<wx?wx-mx:mx>=wx+tile?mx-(wx+tile-1):0,
                  dz=mz<wz?wz-mz:mz>=wz+tile?mz-(wz+tile-1):0;
        const int distance=std::max(dx,dz);
        const int step=distance<16*chunk?8:distance<64*chunk?16:distance<128*chunk?32:64;
        order.push_back({wx,wz,distance,step});
    }
    std::stable_sort(order.begin(),order.end(),[](const Tile& a,const Tile& b){return a.distance<b.distance;});
    const auto countSamples=[&](const Tile& t){
        const int w=std::min(t.x+tile,maxX)-std::max(t.x,minX),
                  d=std::min(t.z+tile,maxZ)-std::max(t.z,minZ);
        return size_t((w+t.step-1)/t.step)*size_t((d+t.step-1)/t.step);
    };
    size_t budget=0;for(const auto& t:order)budget+=countSamples(t);
    // Coarsen farthest tiles first, rather than dropping the edge of the
    // horizon when the sample budget is reached in a mountainous seed.
    for(int pass=0;budget>maxSamples&&pass<5;++pass)
        for(auto t=order.rbegin();t!=order.rend()&&budget>maxSamples;++t){
            if(t->step>=tile)continue;
            budget-=countSamples(*t);t->step*=2;budget+=countSamples(*t);
        }
    frame->footprints.reserve(4096);frame->ranges.reserve(4096);frame->tiles.reserve(order.size());
    std::unordered_map<uint64_t,size_t> oldTiles;
    if(previous&&far_sky_base_reuse_enabled()){
        oldTiles.reserve(previous->tiles.size());
        for(size_t i=0;i<previous->tiles.size();++i)oldTiles.emplace(far_sky_key(previous->tiles[i].x,previous->tiles[i].z),i);
    }
    for(const auto& t:order){
        if(stop.stop_requested())return {};
        // Tile boundaries are globally aligned to all supported sizes.
        const int step=t.step;
        if(step>(t.distance<16*chunk?8:t.distance<64*chunk?16:t.distance<128*chunk?32:64))
            ++frame->coarsenedTiles;
        const int left=std::max(t.x,minX),right=std::min(t.x+tile,maxX),
                  near=std::max(t.z,minZ),far=std::min(t.z+tile,maxZ);
        const uint32_t first=uint32_t(frame->footprints.size());
        const uint32_t samplesBefore=frame->samples;
        // A completed old tile contains all nonempty intervals, including
        // proof that absent footprints evaluated empty. Rebase range offsets
        // while preserving the new frame's canonical ordering and budget.
        if(auto it=oldTiles.find(far_sky_key(t.x,t.z));it!=oldTiles.end()){
            const auto& old=previous->tiles[it->second];
            bool same=old.left==left&&old.near==near&&old.right==right&&old.far==far&&old.step==step&&
                old.samples==countSamples(t)&&old.samples<=maxSamples-frame->samples&&
                size_t(old.first)+old.count<=previous->footprints.size();
            if(same)for(size_t k=old.first;k<size_t(old.first)+old.count;++k){
                const auto& p=previous->footprints[k];
                if(size_t(p.first)+p.count>previous->ranges.size()){same=false;break;}
            }
            if(same){
                for(size_t k=old.first;k<size_t(old.first)+old.count;++k){
                    if(stop.stop_requested())return {};
                    auto p=previous->footprints[k];const auto oldFirst=p.first;p.first=uint32_t(frame->ranges.size());
                    frame->ranges.insert(frame->ranges.end(),previous->ranges.begin()+oldFirst,previous->ranges.begin()+oldFirst+p.count);
                    frame->footprints.push_back(p);
                }
                frame->samples+=old.samples;frame->reusedSamples+=old.samples;++frame->reusedTiles;
                frame->tiles.push_back({t.x,t.z,left,near,right,far,first,old.count,uint16_t(step),old.samples});
                continue;
            }
        }
        for(int z=near;z<far;z+=step)for(int x=left;x<right;x+=step){
            if(stop.stop_requested())return {};
            if(frame->samples>=maxSamples){frame->truncated=true;return frame;}
            const int w=std::min(step,right-x),d=std::min(step,far-z);++frame->samples;
            const auto ranges=column(x+w/2,z+d/2);
            Far_Sky_Footprint p{x,z,uint16_t(w),uint16_t(d),uint32_t(frame->ranges.size()),0};
            for(const auto& r:ranges){
                if(r.x>r.y)break;
                const int lo=std::max(200,int(r.x)),hi=std::min(Config::world_max_y,int(r.y));
                if(lo>hi)continue;
                frame->ranges.push_back({int16_t(lo),int16_t(hi)});++p.count;
            }
            if(p.count)frame->footprints.push_back(p);
        }
        frame->tiles.push_back({t.x,t.z,left,near,right,far,first,uint32_t(frame->footprints.size()-first),
            uint16_t(step),uint16_t(frame->samples-samplesBefore)});
    }
    return frame;
}
// Sparse immutable lookup; only nonempty sky footprints occupy the 8-block
// address grid. Intervals are inclusive voxel Ys in the generator contract.
struct Far_Sky_Lookup {
    const Far_Sky_Frame& frame;
    std::unordered_map<uint64_t,uint32_t> owner;
    explicit Far_Sky_Lookup(const Far_Sky_Frame& f):frame(f){
        owner.reserve(f.footprints.size()*4);
        for(size_t k=0;k<f.footprints.size();++k){
            const auto& p=f.footprints[k];
            for(int z=p.z;z<p.z+p.d;z+=8)for(int x=p.x;x<p.x+p.w;x+=8)
                owner.emplace(far_sky_key(far_sky_floor_div(x,8),far_sky_floor_div(z,8)),uint32_t(k));
        }
    }
    const Far_Sky_Footprint* at(int x,int z)const{
        auto it=owner.find(far_sky_key(far_sky_floor_div(x,8),far_sky_floor_div(z,8)));
        return it==owner.end()?nullptr:&frame.footprints[it->second];
    }
};
// Subtract the neighbor's intervals from our side. Emit half-open Y ranges;
// the top/bottom surfaces stay separate, and shared opaque faces do not exist.
template<class Emit>
void far_sky_walls(const Far_Sky_Lookup& lookup,const Far_Sky_Footprint& p,
                   Far_Sky_Interval own,Emit emit){
    for(int dir=0;dir<4;++dir){
        const bool alongZ=dir<2;
        int pos=alongZ?p.z:p.x,end=pos+(alongZ?p.d:p.w);
        while(pos<end){
            const auto at=[&](int a){return lookup.at(dir==0?p.x-1:dir==1?p.x+p.w:a,
                dir==2?p.z-1:dir==3?p.z+p.d:a);};
            const auto* q=at(pos);
            int next=std::min(end,pos+8);
            while(next<end&&at(next)==q)next=std::min(end,next+8);
            int low=own.low,high=int(own.high)+1;
            if(q)for(size_t k=q->first;k<size_t(q->first)+q->count;++k){
                const auto& r=lookup.frame.ranges[k];if(r.high+1<=low)continue;
                if(r.low>=high)break;
                if(r.low>low)emit(dir,pos,next,low,std::min(high,int(r.low)));
                low=std::max(low,int(r.high)+1);if(low>=high)break;
            }
            if(low<high)emit(dir,pos,next,low,high);
            pos=next;
        }
    }
}
}
