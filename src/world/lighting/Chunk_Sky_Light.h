#pragma once
#include "utils/configs/Config_World.h"
#include "world/lighting/Light_Block_Wave.h"
#include <array>
#include <cstring>
#include <span>

// Solve one chunk against its six current faces. Direct 15 already covers
// every open column down to its roof. All remaining edges cost one, including
// across chunks, so old indirect light can never sustain itself after removal.
namespace Chunk_Sky_Light {
constexpr int n=Config::chunk_size;
static_assert(n==Config::chunk_height && n==32 && Config::max_light_level==15);
struct Cell { int x,y,z; };
constexpr Cell offsets[]={{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};

constexpr Cell face_cell(int face,int a,int b){
    const int edge=face&1?n-1:0;
    if(face<2)return {edge,a,b};
    if(face<4)return {a,edge,b};
    return {a,b,edge};
}

template<class Chunk>
bool can_light_neighbor(const Chunk& from,const Chunk& to,int face,const bool* transparent){
    if(from.get_light_grid().is_uniform() && from.get_sky_light(0,0,0)<=1)return false;
    if(to.get_light_grid().is_uniform() && to.get_sky_light(0,0,0)>=14)return false;
    for(int a=0;a<n;++a)for(int b=0;b<n;++b){
        const auto p=face_cell(face,a,b),q=face_cell(face^1,a,b);
        const int level=from.get_sky_light(p.x,p.y,p.z);
        if(level>1+to.get_sky_light(q.x,q.y,q.z) &&
           transparent[static_cast<uint16_t>(to.get_block(q.x,q.y,q.z))])return true;
    }
    return false;
}

using Levels=std::array<uint8_t,n*n*n>;

// An empty height span means a private worker seed (including a warm direct
// cache). A resident rebuild always supplies the latest column height map.
// Never clear the live grid to direct-only light while the wave is in flight.
template<class Chunk>
bool solve(Chunk& chunk,const std::array<Chunk*,6>& neighbors,const bool* transparent,
           std::span<const int16_t> tops,int base,std::array<bool,6>& faces){
    const bool initial=tops.empty();
    const auto& grid=chunk.get_light_grid();
    if(initial && grid.is_uniform() && grid.get_sky(0,0,0)==15)return false;
    const int height=std::min(n,Config::world_max_y-base+1);
    const auto direct_only=[&]{
        return !initial && chunk.replace_direct_sky(tops,base,faces);
    };
    const bool dark=initial ? grid.is_uniform() && grid.get_sky(0,0,0)==0 :
        *std::min_element(tops.begin(),tops.end())>=base+height-1;
    if(dark){
        bool incoming=false;
        for(const auto* near:neighbors)
            if(near && (!near->get_light_grid().is_uniform() || near->get_sky_light(0,0,0)>1))incoming=true;
        if(!incoming)return initial?false:chunk.set_all_sky_light(0,faces);
    }

    static thread_local Levels old,levels;
    static thread_local Light_Block_Wave wave(n,n,n);
    wave.reset();
    grid.unpack(old.data());
    for(auto& v:old)v>>=4;
    std::array<uint16_t,n> ids;
    std::array<uint32_t,n*n> receivers{};
    bool shaded=false;
    for(int y=0;y<height;++y)for(int z=0;z<n;++z){
        const int row=y*n+z;
        uint32_t direct=0;
        if(initial){
            for(int x=0;x<n;++x)direct|=uint32_t(old[row*n+x]==15)<<x;
        }else direct=uint32_t(Light_DOD::direct_sky_word(tops.data()+z*n,int16_t(base+y),n));
        wave.seed_full_word(0,y,z,direct);
        if(direct==UINT32_MAX)continue;
        chunk.get_blocks().unpack_row(y,z,ids.data());
        uint32_t open=0;
        for(int x=0;x<n;++x)open|=uint32_t(transparent[ids[x]])<<x;
        receivers[row]=open&~direct;
        shaded|=receivers[row]!=0;
        wave.set_transparent_word(0,y,z,receivers[row]);
    }
    if(!shaded)return direct_only();
    for(int face=0;face<6;++face){
        const auto* near=neighbors[face];
        if(!near || (near->get_light_grid().is_uniform() && near->get_sky_light(0,0,0)<=1))continue;
        for(int a=0;a<n;++a)for(int b=0;b<n;++b){
            const auto p=face_cell(face,a,b);
            if(!(receivers[p.y*n+p.z]&(1u<<p.x)))continue;
            const auto q=face_cell(face^1,a,b);
            const auto v=near->get_sky_light(q.x,q.y,q.z);
            if(v>1)wave.seed(p.x,p.y,p.z,uint8_t(v-1));
        }
    }
    if(wave.done())return direct_only();
    levels.fill(0);
    while(!wave.done())wave.advance(4096,levels.data());
    // Keep padding outside the partial top chunk and the block-light channel.
    const int count=height*n*n;
    if(std::memcmp(old.data(),levels.data(),count)==0)return false;
    std::copy(old.begin()+count,old.end(),levels.begin()+count);
    for(int face=0;face<6;++face){
        for(int a=0;a<n && !faces[face];++a)for(int b=0;b<n;++b){
            const auto p=face_cell(face,a,b);
            const auto i=(p.y*n+p.z)*n+p.x;
            if(old[i]!=levels[i]){faces[face]=true;break;}
        }
    }
    chunk.assign_resolved_sky_light(levels);
    return true;
}
}
