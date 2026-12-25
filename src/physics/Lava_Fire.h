#pragma once
#include "physics/Fire_Simulation.h"
#include <array>

namespace Lava_Fire {
inline constexpr unsigned step_ticks=20, max_ignitions_per_section=2, max_exposed_lava=48;
inline constexpr glm::ivec3 adjacent[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}};
// Candidate flames are air cells adjacent to or just above a lava cell. A dry
// combustible neighbor is required; solid and liquid cells are never replaced.
template<class Wet>
unsigned scan(Chunk_Manager& chunks,Fire_Simulation& fire,glm::ivec3 key,uint64_t second,Wet&& wet){
    const auto* chunk=chunks.get_chunk(key.x,key.y,key.z);
    if(!chunk||!chunk->get_blocks().any_used_block([](Block_ID id){return id==Block_ID(Block_Types::Lava);}))return 0;
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    constexpr size_t cells=Chunk_Block_Grid::voxel_count;
    const glm::ivec3 origin=key*glm::ivec3(n,h,n);
    std::array<Block_ID,cells> blocks;chunk->get_blocks().unpack(blocks.data());
    // Start at a different offset each pass; in a lake the candidate/edit
    // budgets are independent of its volume. Empty palettes cost no unpack.
    const size_t start=size_t(second*104729ull)%cells;
    unsigned ignited=0,exposed=0;
    auto air=[&](glm::ivec3 p){
        auto l=p-origin;
        if(l.x>=0&&l.x<n&&l.y>=0&&l.y<h&&l.z>=0&&l.z<n)
            return blocks[size_t(l.y)*n*n+size_t(l.z)*n+size_t(l.x)]==Block_ID(Block_Types::Air);
        const auto q=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        return chunks.is_chunk_loaded(q.x,q.y,q.z)&&chunks.get_block_world(p.x,p.y,p.z)==Block_Types::Air;
    };
    for(size_t k=0;k<cells&&ignited<max_ignitions_per_section&&exposed<max_exposed_lava;++k){
        size_t i=(start+k)%cells;if(blocks[i]!=Block_ID(Block_Types::Lava))continue;
        const glm::ivec3 p=origin+glm::ivec3(int(i%n),int(i/(n*n)),int((i/n)%n));
        bool has_open=false;for(unsigned d=0;d<5;++d)if(air(p+adjacent[d])){has_open=true;break;}
        if(!has_open)continue;
        ++exposed;
        const auto up=p+glm::ivec3(0,1,0);
        // Take an air cell beside lava or above it; second level requires
        // an unobstructed lower step. Reload the target following earlier edits.
        for(unsigned j=0;j<10&&ignited<max_ignitions_per_section;++j){
            const auto target=j<5?p+adjacent[j]:up+adjacent[j-5];
            if(j>=5&&(!air(up)||chunks.get_block_world(up.x,up.y,up.z)!=Block_Types::Air))continue;
            if(target.y<Config::world_min_y||target.y>Config::world_max_y||!air(target))continue;
            if(chunks.get_block_world(target.x,target.y,target.z)!=Block_Types::Air||wet(target))continue;
            bool fuel=false;for(const auto& dir:adjacent)if(Fire_Simulation::burnable_at(target+dir,chunks)){fuel=true;break;}
            if(fuel&&fire.ignite(target,chunks)){++ignited;break;}
        }
    }
    return ignited;
}
template<class Wet>
unsigned tick(Chunk_Manager& chunks,Fire_Simulation& fire,glm::ivec3 center,uint64_t tick,bool enabled,Wet&& wet){
    if(!enabled||!tick||tick%step_ticks!=0)return 0;
    const auto key=chunks.get_chunk_coords_for_world(center.x,center.y,center.z);
    const uint64_t second=tick/step_ticks;
    const unsigned i=unsigned((second-1)%27u);
    const auto neighbor=key+glm::ivec3(int(i%3u)-1,int(i/9u)-1,int((i/3u)%3u)-1);
    unsigned count=scan(chunks,fire,key,second,wet);
    if(neighbor!=key)count+=scan(chunks,fire,neighbor,second,wet);
    return count;
}
}
