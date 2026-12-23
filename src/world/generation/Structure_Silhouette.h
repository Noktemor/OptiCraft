#pragma once
#include "world/generation/Structure_Pack.h"
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace Structure_Silhouette {
// One 8x8 sample bin inside a 32x32 horizontal column. Bounds are
// the observed occupied footprint, not a complete template AABB.
// Never interpreted as a block, collidable body or saved object.
struct Bin {
    uint8_t x0=0,x1=0,z0=0,z1=0;
    int16_t y0=0,y1=0;
    uint16_t material=0;
    bool occupied=false;
};
struct Column {
    int x=0,z=0;
    uint8_t sources=0; // bit 0 village, bit 1 surface temple family
    std::array<Bin,16> bins{};
    bool empty()const noexcept{
        return std::none_of(bins.begin(),bins.end(),[](const auto& b){return b.occupied;});
    }
    void insert(int lx,int y,int lz,uint16_t material)noexcept{
        if(lx<0||lx>=32||lz<0||lz>=32||y<Config::world_min_y||y>Config::world_max_y)return;
        auto& b=bins[size_t(lz/8)*4+size_t(lx/8)];
        if(!b.occupied){b={uint8_t(lx),uint8_t(lx+1),uint8_t(lz),uint8_t(lz+1),
            int16_t(y),int16_t(y+1),material,true};return;}
        b.x0=std::min(b.x0,uint8_t(lx));b.x1=std::max(b.x1,uint8_t(lx+1));
        b.z0=std::min(b.z0,uint8_t(lz));b.z1=std::max(b.z1,uint8_t(lz+1));
        b.y0=std::min(b.y0,int16_t(y));
        if(y+1>b.y1){b.y1=int16_t(y+1);b.material=material;}
    }
};
// Uses exactly the template transform used by authoritative worldgen.
// Candidate/filter ownership is a caller policy; buildings below the
// foundation, fluids, air and non-solid decorative voxels are omitted.
template<class Solid>
void accumulate(Column& column,const Structure_Template& t,const Structure_Instance& inst,Solid solid,
    int minY=Config::world_min_y,int maxY=Config::world_max_y){
    const int64_t x0=int64_t(column.x)*32,z0=int64_t(column.z)*32;
    for(const auto& v:t.voxels){
        if(v.type==Block_Types::Air||v.y<0)continue;
        int x,y,z;Structure_Pack::world_position(t,inst,v,x,y,z);
        if(x<x0||x>=x0+32||z<z0||z>=z0+32||y<inst.base_world_y||y<minY||y>maxY||!solid(v.type))continue;
        column.insert(int(x-x0),y,int(z-z0),uint16_t(v.type));
    }
}
}
