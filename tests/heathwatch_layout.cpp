#include "world/structures/Temple_Loot.h"
#include <cassert>
#include <set>
#include <tuple>
#include <queue>
#include <map>
#include <iostream>

using B=Block_Types;
using Cell=std::tuple<int,int,int>;
static void validate(unsigned seed){
    const auto l=make_temple_layout(seed,false,Temple_Kind::Heathwatch);
    const auto copy=make_temple_layout(seed,false,Temple_Kind::Heathwatch);
    assert(l.kind==Temple_Kind::Heathwatch&&l.size_x==49&&l.size_z==49&&l.size_y==19);
    assert(l.chests.size()==4&&l.secret_chests.size()==2&&l.spawners.size()==2);
    assert(l.blocks.size()==copy.blocks.size()&&l.tile_offsets==copy.tile_offsets);
    std::map<Cell,B> grid;
    for(unsigned tile=0;tile<16;++tile)
        for(unsigned i=l.tile_offsets[tile];i<l.tile_offsets[tile+1];++i){
            const auto& b=l.blocks[i];const auto& c=copy.blocks[i];
            assert(std::tie(b.x,b.y,b.z,b.type,b.meta)==std::tie(c.x,c.y,c.z,c.type,c.meta));
            assert(b.x>=8&&b.x<=40&&b.z>=9&&b.z<=43&&b.y>=1&&b.y<=18);
            assert((b.x/16)+(b.z/16)*4==int(tile));
            assert(grid.emplace(Cell{b.x,b.y,b.z},b.type).second);
        }
    const auto at=[&](int x,int y,int z) {
        auto it=grid.find({x,y,z});return it==grid.end()?B::Stone:it->second;
    };
    const auto pass=[&](int x,int y,int z){const auto b=at(x,y,z);return b==B::Air||b==B::Torch;};
    const auto walk=[&](int x,int y,int z){return pass(x,y,z)&&pass(x,y+1,z)&&!pass(x,y-1,z);};
    constexpr int dirs[4][2]={{0,-1},{1,0},{0,1},{-1,0}};
    std::set<Cell> visited;
    std::queue<Cell> frontier;
    const auto visit=[&](int x,int y,int z){if(walk(x,y,z)&&visited.emplace(x,y,z).second)frontier.emplace(x,y,z);};
    visit(24,6,43);
    while(!frontier.empty()){
        auto [x,y,z]=frontier.front();frontier.pop();
        for(auto& d:dirs)for(int dy=-1;dy<=1;++dy){
            // Check clearance on both sides at the higher edge of a jump.
            if(pass(x,y+2,z)&&pass(x+d[0],y+1+std::max(0,dy),z+d[1]))
                visit(x+d[0],y+dy,z+d[1]);
        }
    }
    assert(visited.contains({8,6,32})&&visited.contains({40,6,23}));
    for(const auto& cage:l.spawners){
        assert(at(cage.x,cage.y,cage.z)==B::Dungeon_Spawner);
        for(auto& d:dirs){
            const auto x=cage.x+2*d[0],z=cage.z+2*d[1];
            assert(walk(x,6,z)&&at(x,11,z)==B::Spruce_Planks&&visited.contains({x,6,z}));
        }
    }
    assert(l.spawners[1].x-l.spawners[0].x>=12);
    for(const auto& c:l.chests){
        assert(at(c.x,c.y,c.z)==B::Chest&&pass(c.x,c.y+1,c.z));
        bool reach=false;for(auto& d:dirs)reach|=visited.contains({c.x+d[0],c.y,c.z+d[1]});assert(reach);
        auto info=temple_chest_lookup(l,c.x,c.y,c.z);assert(info&&info->upper_prize==(c.y==12));
        Block_Entity e{};e.type=Block_Entity_Type::Chest;e.slots.resize(Block_Entity_Slots::chest);
        Temple_Loot::fill_detected(e,seed,c.x,c.y+71,c.z,*info);
        auto snapshot=e.slots;
        Temple_Loot::fill_detected(e,seed+1,c.x,c.y-9,c.z,*info);
        const bool lower_hidden=(c.x==35&&c.y==6&&c.z==12);
        int count=0,charm=0,fading=0;
        for(size_t j=0;j<e.slots.size();++j){
            const auto& s=e.slots[j];assert(s.type==snapshot[j].type&&s.count==snapshot[j].count&&
                                             Enchanting::same_ranks(s,snapshot[j]));
            count+=!s.is_empty();charm+=s.type==k_life_charm_item?s.count:0;
            if(Enchanting::level(s,Enchanting::Kind::Fading_Trace)){
                assert(s.type==B::Enchanted_Book&&s.count==1&&
                       Enchanting::level(s,Enchanting::Kind::Fading_Trace)==1);
                for(size_t k=0;k<j;++k)assert(!e.slots[k].is_empty());
                ++fading;
            }
        }
        assert(count==4+lower_hidden&&charm==(c.y==12?1:0)&&fading==lower_hidden);
    }
}
int main(){
    for(unsigned seed:{0u,1u,17u,4294967295u})validate(seed);
    std::cout<<"PASS Heathwatch: deterministic tile overlay, stairs, alternate gates, 2x4 covered cage positions, four accessible chests, one guaranteed loft charm, lower-vault Fading Trace\n";
}
