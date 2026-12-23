#include "world/structures/Ocean_Layout.h"
#include "world/structures/Ocean_Loot.h"
#include "world/structures/Ocean_Regions.h"
#include <array>
#include <cassert>
#include <iostream>
#include <map>
#include <queue>
#include <set>

using B=Block_Types;
using Key=std::array<int,3>;
int main(){
 unsigned sites=0;
 for(int z=-20;z<=20;++z)for(int x=-20;x<=20;++x){
    const bool legacy=Ocean_Regions::candidate(31337,x,z),survey=Ocean_Regions::survey_candidate(31337,x,z);
    assert(!(legacy&&survey));
    assert(bool(Ocean_Regions::site(31337,x,z,39,63))==legacy);
    assert(bool(Ocean_Regions::site(31337,x,z,39,63,true))==survey);
    assert(!Ocean_Regions::site(31337,x,z,51,63,true));
    sites+=survey;
 }
 assert(sites>350);
 for(unsigned seed=0;seed<64;++seed){
    const auto layout=make_ocean_survey(seed);
    assert(layout.survey&&layout.chests.size()==1&&layout.secret_chests.empty()&&layout.dry_air.empty());
    std::map<Key,B> grid;
    for(int tile=0;tile<16;++tile)for(size_t i=layout.tile_offsets[tile];i<layout.tile_offsets[tile+1];++i){
        const auto& b=layout.blocks[i];
        assert(b.z/16*4+b.x/16==tile);
        assert(grid.emplace(Key{b.x,b.y,b.z},b.type).second&&b.type!=B::Air);
    }
    const auto c=layout.chests.front();
    assert((grid.at({c.x,c.y,c.z})==B::Chest));
    assert((grid.at({24,12,30})==B::Sea_Lantern));
    // A two-block-high continuous flooded route with no mining.
    const auto water=[&](Key p){const auto i=grid.find(p);return i!=grid.end()&&i->second==B::Water;};
    assert((grid.at({24,5,19})==B::Deep_Stone));
    assert((grid.at({26,5,19})==B::Water));
    std::set<Key> seen;
    std::queue<Key> q;
    q.push({24,5,34});seen.insert({24,5,34});
    while(!q.empty()){
        auto p=q.front();q.pop();
        for(const auto& d:{Key{1,0,0},Key{-1,0,0},Key{0,0,1},Key{0,0,-1}}){
            Key n{p[0]+d[0],p[1],p[2]+d[2]};
            if(n[0]<21||n[0]>27||n[2]<13||n[2]>34)continue;
            if(water(n)&&water({n[0],n[1]+1,n[2]})&&seen.insert(n).second)q.push(n);
        }
    }
    assert(seen.contains({c.x,c.y,c.z+1}));
    auto e=Block_Entity::make(Block_Entity_Type::Chest),another=e;
    Ocean_Loot::fill_survey(e,seed,-32,29,80);
    Ocean_Loot::fill_survey(another,seed,-32,29,80);
    unsigned n=0;bool sponge=false,glow=false,shards=false,crystals=false;
    for(size_t i=0;i<e.slots.size();++i){
        const auto& s=e.slots[i];const auto& t=another.slots[i];
        assert(s.type==t.type&&s.count==t.count);
        if(s.is_empty())continue;
        ++n;sponge|=s.type==B::Wet_Sponge&&s.count==1;
        glow|=s.type==B::Glow_Shard&&s.count>=1&&s.count<=3;
        shards|=s.type==B::Prismarine_Shard&&s.count>=4&&s.count<=7;
        crystals|=s.type==B::Prismarine_Crystals&&s.count>=5&&s.count<=7;
    }
    assert(n==6&&sponge&&glow&&shards&&crystals);
    Ocean_Loot::fill_survey(e,seed+1,32,50,-80);
    for(size_t i=0;i<e.slots.size();++i)assert(e.slots[i].type==another.slots[i].type&&e.slots[i].count==another.slots[i].count);
 }
 std::cout<<"PASS 1681 region cells and 64 flooded routes with stable survey loot\n";
}
