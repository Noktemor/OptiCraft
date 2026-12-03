#include "world/structures/Mine_Layout.h"
#include "world/structures/Mine_Regions.h"
#include "world/structures/Mine_Loot.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <vector>

namespace {
using Key=std::tuple<int,int,int>;
std::map<Key,Block_Types> compose(const Mine_Layout& layout){
    std::map<Key,Block_Types> blocks;
    for(const auto& b:layout.blocks){
        const auto [it,ok]=blocks.emplace(Key{b.x,b.y,b.z},b.type);
        assert(ok); // Each local coordinate emitted exactly once.
    }
    return blocks;
}
void validate(uint32_t seed){
    auto a=make_mine_layout(seed), b=make_mine_layout(seed);
    assert(a.size_x==129 && a.size_y==16 && a.size_z==129);
    assert(a.blocks.size()==b.blocks.size() && a.chests.size()==b.chests.size());
    for(size_t i=0;i<a.blocks.size();++i){
        const auto& x=a.blocks[i];const auto& y=b.blocks[i];
        assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.type==y.type);
        assert(x.x>=0&&x.x<a.size_x&&x.z>=0&&x.z<a.size_z&&x.y>=0&&x.y<a.size_y);
    }
    const auto blocks=compose(a);
    assert(a.tile_offsets.front()==0 && a.tile_offsets.back()==a.blocks.size());
    for(int tile=0;tile<Mine_Layout::tile_count*Mine_Layout::tile_count;++tile){
        assert(a.tile_offsets[std::size_t(tile)]<=a.tile_offsets[std::size_t(tile+1)]);
        for(uint32_t i=a.tile_offsets[std::size_t(tile)];i<a.tile_offsets[std::size_t(tile+1)];++i){
            const auto& b=a.blocks[i];
            assert((b.z/16)*Mine_Layout::tile_count+b.x/16==tile);
        }
    }
    assert(!a.chests.empty() && a.chests.size()<=16);
    for(const auto& chest:a.chests){
        assert(blocks.at({chest.x,chest.y,chest.z})==Block_Types::Chest);
        auto first=Block_Entity::make(Block_Entity_Type::Chest);
        auto second=Block_Entity::make(Block_Entity_Type::Chest);
        Mine_Loot::fill(first,seed,chest.x-481,chest.y+12,chest.z+700);
        Mine_Loot::fill(second,seed,chest.x-481,chest.y+12,chest.z+700);
        int filled=0;
        for(size_t i=0;i<first.slots.size();++i){
            assert(first.slots[i].type==second.slots[i].type && first.slots[i].count==second.slots[i].count);
            filled+=!first.slots[i].is_empty();
        }
        assert(filled>=3&&filled<=7);
    }
    // All segments must be walkably connected by the 9-step ramp. Treat
    // rails as passable floor fittings, but never beams or solid planks.
    auto passable=[&](int x,int y,int z){
        auto it=blocks.find({x,y,z});
        return it!=blocks.end() && (it->second==Block_Types::Air || it->second==Block_Types::Mine_Rail);
    };
    auto floor=[&](int x,int y,int z){
        auto it=blocks.find({x,y,z});
        return it!=blocks.end() && (it->second==Block_Types::Spruce_Planks || it->second==Block_Types::Stone);
    };
    std::set<Key> visited;
    std::queue<Key> q;
    const Key start{12,1,64};
    assert(passable(12,2,64) && floor(12,1,64));
    q.push(start);visited.insert(start);
    while(!q.empty()){
        auto [x,y,z]=q.front();q.pop();
        for(const auto& [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})
          for(int dy=-1;dy<=1;++dy){
            const int nx=x+dx,ny=y+dy,nz=z+dz;
            Key dest{nx,ny,nz};
            if(!visited.contains(dest)&&floor(nx,ny,nz)&&passable(nx,ny+1,nz)&&passable(nx,ny+2,nz)){
                visited.insert(dest);q.push(dest);
            }
          }
    }
    // All levels can be reached from the original mine entrance.
    assert(visited.contains({108,10,64}));
    assert(visited.contains({64,10,112}));
    assert(visited.contains({104,1,64}));
    for(const auto& chest:a.chests){
        bool adjacent=false;
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}}){
            adjacent|=visited.contains(Key{chest.x+dx,chest.y-1,chest.z+dz});
        }
        assert(adjacent && "Generated mine chest is not reachable on foot");
    }

    // Each physical block belongs to exactly one chunk, even for negative
    // coordinates and for mine corridors spanning all three axes.
    const int ox=-151+(seed%30),oy=11+(seed%7),oz=-83+(seed%19);
    std::map<std::tuple<int,int,int>,int> per_chunk;
    size_t clipped=0;
    for(const auto& block:a.blocks){
        const int x=ox+block.x,y=oy+block.y,z=oz+block.z;
        const auto cx=Mine_Regions::floor_div(x,32),cy=Mine_Regions::floor_div(y,32),cz=Mine_Regions::floor_div(z,32);
        assert(x>=cx*32&&x<cx*32+32 && y>=cy*32&&y<cy*32+32 && z>=cz*32&&z<cz*32+32);
        ++per_chunk[{cx,cy,cz}];++clipped;
    }
    assert(clipped==a.blocks.size());
    assert(per_chunk.size()>=8);
}
}
int main(){
    for(uint32_t seed=1;seed<=128;++seed)validate(seed);
    for(int x=-24;x<24;++x)for(int z=-18;z<18;++z){
        auto a=Mine_Regions::site(951u,x,z,112,63);
        auto b=Mine_Regions::site(951u,x,z,112,63);
        assert(a.has_value()==b.has_value());
        if(a){
            assert(a->x==b->x&&a->y==b->y&&a->z==b->z&&a->layout_seed==b->layout_seed);
            assert(Mine_Regions::floor_div(a->x+64,Mine_Regions::cell_size)==x);
            assert(Mine_Regions::floor_div(a->z+64,Mine_Regions::cell_size)==z);
        }
    }
    std::cout<<"mines: 128 deterministic layouts, walkable levels, loot, chunk boundaries, regional candidates PASS\n";
}
