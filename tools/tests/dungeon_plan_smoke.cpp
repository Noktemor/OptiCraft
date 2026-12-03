#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/structures/Dungeon_Loot.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <queue>
#include <sstream>
#include <tuple>
#include <vector>

namespace {
using Key=std::tuple<int,int,int>;
std::map<Key,Block_Types> compose(const Dungeon_Layout& d){
    std::map<Key,Block_Types> m;
    for(const auto& b:d.blocks)m[{b.x,b.y,b.z}]=b.type;
    return m;
}
void check_room_connections(const Dungeon_Layout& d){
    assert(d.size_x==55 && d.size_z==55 && d.size_y==6);
    assert(d.rooms.size()>=5 && d.rooms.size()<=8);
    assert(d.connections.size()+1==d.rooms.size());
    assert(d.chests.size()>=2 && d.chests.size()<=3);
    assert(d.spawner.type==Block_Types::Dungeon_Spawner);
    auto world=compose(d);
    std::array<uint8_t,55*55> visible{};
    std::queue<std::pair<int,int>> q;
    q.push({d.rooms[0].x,d.rooms[0].z});
    visible[d.rooms[0].z*55+d.rooms[0].x]=1;
    while(!q.empty()){
        auto [x,z]=q.front();q.pop();
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}}){
            const int a=x+dx,b=z+dz;
            if(a<0||a>=55||b<0||b>=55||visible[b*55+a])continue;
            const auto it=world.find({a,1,b});
            if(it==world.end()||it->second!=Block_Types::Air)continue;
            visible[b*55+a]=1;q.push({a,b});
        }
    }
    for(const auto& r:d.rooms)assert(visible[r.z*55+r.x]);
    for(const auto& c:d.chests){
        assert(world.at({c.x,c.y,c.z})==Block_Types::Chest);
        // При разбиении по чанкам не должны исчезать клетки с сундуками.
        assert(c.y==1 && c.x>0 && c.z>0);
    }
    assert(world.at({d.spawner.x,d.spawner.y,d.spawner.z})==Block_Types::Dungeon_Spawner);
    for(const auto& [key,type]:world){
        auto [x,y,z]=key;
        assert(x>=0&&x<d.size_x&&z>=0&&z<d.size_z&&y>=0&&y<d.size_y);
        assert(type!=Block_Types::Dungeon_Spawner || (x==d.spawner.x && z==d.spawner.z));
    }
}
void check_chunk_clipping(const Dungeon_Layout& d,int origin_x,int origin_y,int origin_z){
    const auto source=compose(d);
    std::map<Key,Block_Types> clipped;
    const int min_cx=Dungeon_Regions::floor_div(origin_x,32),max_cx=Dungeon_Regions::floor_div(origin_x+d.size_x-1,32);
    const int min_cz=Dungeon_Regions::floor_div(origin_z,32),max_cz=Dungeon_Regions::floor_div(origin_z+d.size_z-1,32);
    const int min_cy=Dungeon_Regions::floor_div(origin_y,32),max_cy=Dungeon_Regions::floor_div(origin_y+d.size_y-1,32);
    for(int cz=min_cz;cz<=max_cz;++cz)for(int cy=min_cy;cy<=max_cy;++cy)for(int cx=min_cx;cx<=max_cx;++cx){
        for(const auto& [local,kind]:source){
            auto [x,y,z]=local;x+=origin_x;y+=origin_y;z+=origin_z;
            if(Dungeon_Regions::floor_div(x,32)==cx&&Dungeon_Regions::floor_div(y,32)==cy&&Dungeon_Regions::floor_div(z,32)==cz){
                const auto [it,unique]=clipped.emplace(Key{x,y,z},kind);
                assert(unique);
            }
        }
    }
    assert(clipped.size()==source.size());
}
void check_loot(uint32_t seed,int x,int y,int z){
    auto a=Block_Entity::make(Block_Entity_Type::Chest);
    auto b=Block_Entity::make(Block_Entity_Type::Chest);
    Dungeon_Loot::fill(a,seed,x,y,z);
    Dungeon_Loot::fill(b,seed,x,y,z);
    int count=0;
    for(size_t i=0;i<a.slots.size();++i){
        assert(a.slots[i].type==b.slots[i].type && a.slots[i].count==b.slots[i].count);
        if(!a.slots[i].is_empty())++count;
    }
    assert(count>=3 && count<=7);
}
}
int main(){
    std::size_t variants=0;
    for(uint32_t seed=1;seed<=320;++seed){
        auto a=make_dungeon_layout(seed);
        auto b=make_dungeon_layout(seed);
        assert(a.blocks.size()==b.blocks.size());
        for(size_t i=0;i<a.blocks.size();++i){
            const auto& x=a.blocks[i],&y=b.blocks[i];
            assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.type==y.type);
        }
        check_room_connections(a);
        check_chunk_clipping(a,int(seed)%79-51,30+int(seed)%7,int(seed*3)%95-65);
        check_loot(seed,int(seed)*17,42,-int(seed)*11);
        ++variants;
    }
    for(int cx=-48;cx<48;++cx)for(int cz=-16;cz<16;++cz){
        const auto hash=Dungeon_Regions::region_hash(789u,cx,cz,0xD0D07Eull);
        auto a=Dungeon_Regions::site(789u,cx,cz,95,63);
        auto b=Dungeon_Regions::site(789u,cx,cz,95,63);
        assert(a.has_value()==b.has_value());
        if(a){
            assert(hash%100<42);
            assert(a->x==b->x&&a->y==b->y&&a->z==b->z&&a->layout_seed==b->layout_seed);
            assert(Dungeon_Regions::floor_div(a->x+Dungeon_Regions::half_extent,256)==cx);
            assert(Dungeon_Regions::floor_div(a->z+Dungeon_Regions::half_extent,256)==cz);
        }
    }
    assert(Dungeon_Regions::floor_div(-1,256)==-1);
    assert(Dungeon_Regions::floor_div(-256,256)==-1);
    assert(Dungeon_Regions::floor_div(-257,256)==-2);
    std::cout<<"dungeon plans: "<<variants<<" variants, 3072 region probes, loot and clipping passed\n";
}
