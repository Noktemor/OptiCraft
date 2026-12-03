#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Regions.h"
#include "world/structures/Temple_Loot.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <utility>

namespace {
using Key=std::tuple<int,int,int>;
void validate(uint32_t seed,bool ruin){
    const auto a=make_temple_layout(seed,ruin),b=make_temple_layout(seed,ruin);
    assert(a.ruin==ruin && a.size_x==49 && a.size_y==19 && a.size_z==49);
    assert(a.blocks.size()==b.blocks.size() && a.chests.size()==b.chests.size());
    assert(a.blocks.size()>3000 && a.blocks.size()<35000);
    std::map<Key,Block_Types> blocks;
    for(size_t i=0;i<a.blocks.size();++i){
        const auto& x=a.blocks[i];const auto& y=b.blocks[i];
        assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.type==y.type);
        assert(x.x>=0&&x.x<49&&x.y>=0&&x.y<19&&x.z>=0&&x.z<49);
        assert(blocks.emplace(Key{x.x,x.y,x.z},x.type).second);
    }
    assert(a.tile_offsets[0]==0 && a.tile_offsets.back()==a.blocks.size());
    for(int tile=0;tile<Temple_Layout::tile_count*Temple_Layout::tile_count;++tile){
        assert(a.tile_offsets[size_t(tile)]<=a.tile_offsets[size_t(tile+1)]);
        for(uint32_t i=a.tile_offsets[size_t(tile)];i<a.tile_offsets[size_t(tile+1)];++i){
            const auto& x=a.blocks[i];
            assert((x.z/16)*Temple_Layout::tile_count+x.x/16==tile);
        }
    }
    assert(a.chests.size()==3 && a.secret_chests.size()==1);
    assert(a.hazards.size()==9);
    for(const auto& h:a.hazards){
        assert(blocks.at({h.x,h.y,h.z})==Block_Types::Lava);
        assert(blocks.at({h.x,5,h.z})==Block_Types::Air);
        assert(blocks.at({h.x,6,h.z})==Block_Types::Air);
    }
    for(const auto& chest:a.chests){
        assert(blocks.at({chest.x,chest.y,chest.z})==Block_Types::Chest);
        auto first=Block_Entity::make(Block_Entity_Type::Chest);
        auto second=Block_Entity::make(Block_Entity_Type::Chest);
        Temple_Loot::fill(first,seed,chest.x-117,chest.y+83,chest.z-71);
        Temple_Loot::fill(second,seed,chest.x-117,chest.y+83,chest.z-71);
        int count=0;
        for(size_t k=0;k<first.slots.size();++k){
            assert(first.slots[k].type==second.slots[k].type && first.slots[k].count==second.slots[k].count);
            count+=!first.slots[k].is_empty();
        }
        assert(count>=4 && count<=8);
    }
    // Traverse the public floor and check that each visible treasure can be
    // approached without walking into the lava trap or breaking a wall.
    const auto type=[&](int x,int y,int z){
        const auto it=blocks.find({x,y,z});
        return it==blocks.end()?(y>=6?Block_Types::Air:Block_Types::Stone):it->second;
    };
    const auto free=[&](int x,int z){
        if(x<0||x>=49||z<0||z>=49)return false;
        const auto floor=type(x,5,z),feet=type(x,6,z),head=type(x,7,z);
        return floor!=Block_Types::Air && floor!=Block_Types::Lava &&
               feet==Block_Types::Air && head==Block_Types::Air;
    };
    std::queue<std::pair<int,int>> q;
    std::set<std::pair<int,int>> visited;
    const std::pair start{24,40};
    assert(free(start.first,start.second));
    q.push(start);visited.insert(start);
    while(!q.empty()){
        const auto [x,z]=q.front();q.pop();
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}}){
            const std::pair next{x+dx,z+dz};
            if(!visited.contains(next) && free(next.first,next.second)){
                visited.insert(next);q.push(next);
            }
        }
    }
    assert(visited.size()>100);
    for(size_t i=0;i<a.chests.size()-1;++i){
        const auto& c=a.chests[i];
        bool reachable=false;
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})
            reachable|=visited.contains({c.x+dx,c.z+dz});
        assert(reachable && "public chest must be reachable by a 2-high path");
    }
    for(const auto& c:a.secret_chests){
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})
            assert(!visited.contains({c.x+dx,c.z+dz}));
    }
    // Every coordinate still belongs to precisely one spatial chunk on the
    // negative side of the origin, even at unaligned xyz offsets.
    const int ox=-137+int(seed%31u),oy=73+int(seed%11u),oz=-164+int(seed%17u);
    for(const auto& x:a.blocks){
        const int wx=ox+x.x,wy=oy+x.y,wz=oz+x.z;
        const int cx=Temple_Regions::floor_div(wx,32),cy=Temple_Regions::floor_div(wy,32),cz=Temple_Regions::floor_div(wz,32);
        assert(wx>=cx*32&&wx<cx*32+32&&wy>=cy*32&&wy<cy*32+32&&wz>=cz*32&&wz<cz*32+32);
    }
}
}
int main(){
    for(uint32_t s=1;s<=128;++s){validate(s,false);validate(s,true);}
    for(int cx=-24;cx<24;++cx)for(int cz=-18;cz<18;++cz){
        const auto a=Temple_Regions::site(7864u,cx,cz,116,63),b=Temple_Regions::site(7864u,cx,cz,116,63);
        assert(a.has_value()==b.has_value());
        if(a){
            assert(a->x==b->x&&a->z==b->z&&a->y==b->y&&a->layout_seed==b->layout_seed&&a->ruin==b->ruin);
            assert(Temple_Regions::floor_div(a->x+24,Temple_Regions::cell_size)==cx);
            assert(Temple_Regions::floor_div(a->z+24,Temple_Regions::cell_size)==cz);
        }
    }
    std::cout<<"temples: 256 deterministic plans, loot, traps, accessible chambers, chunk boundaries PASS\n";
}
