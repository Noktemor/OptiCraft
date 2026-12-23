#include "world/structures/Nether_Structures.h"
#include "world/structures/Nether_Loot.h"
#include <array>
#include <cassert>
#include <iostream>
#include <queue>
#include <set>

int main(){
 using B=Block_Types;
 using namespace Nether_Structures;
 unsigned legacy=0,extra=0,connected=0;
 for(int z=-18;z<=18;++z)for(int x=-18;x<=18;++x){
    const auto previous=site(31337,x,z),candidate=site(31337,x,z,true);
    assert(!(previous&&candidate));
    legacy+=bool(previous);extra+=bool(candidate);
    if(!candidate)continue;
    const auto terrace=[](int,int y,int){return y<=72?B::Nether_Rock:B::Air;};
    const auto anchors=anchor_waystation(*candidate,terrace);
    assert(anchors&&anchors->y==72&&anchors->kind==Kind::Waystation);
    assert(!anchor_waystation(*candidate,[](int,int,int){return B::Lava;}));
    assert(!anchor_waystation(*candidate,[&](int,int y,int z){
        return z==candidate->z+7?B::Lava:terrace(0,y,z);
    }));
    assert(!anchor_waystation(*candidate,[&](int,int y,int z){
        return z>=candidate->z+8?B::Nether_Rock:terrace(0,y,z);
    }));
    const auto s=*anchors;
    auto block=[&](int x,int y,int z){return block_at(s,s.x+x,s.y+y,s.z+z);};
    assert(block(-3,1,-3)==B::Chest&&block(-3,2,-3)==B::Air);
    assert(block(-2,3,6)==B::Nether_Ember&&block(2,3,6)==B::Nether_Ember);
    using K=std::array<int,2>;
    std::queue<K> q;std::set<K> seen;
    q.push({0,6});seen.insert({0,6});
    while(!q.empty()){
        auto k=q.front();q.pop();
        for(auto d:{K{-1,0},K{1,0},K{0,1},K{0,-1}}){
            const K next{k[0]+d[0],k[1]+d[1]};
            if(block(next[0],0,next[1])==B::Basalt&&block(next[0],1,next[1])==B::Air&&
                block(next[0],2,next[1])==B::Air&&seen.insert(next).second)q.push(next);
        }
    }
    assert(seen.contains({-3,-2}));
    auto e=Block_Entity::make(Block_Entity_Type::Chest),copy=e;
    Nether_Loot::fill_waystation(e,31337,s.x-3,s.y+1,s.z-3);
    Nether_Loot::fill_waystation(copy,31337,s.x-3,s.y+1,s.z-3);
    Nether_Loot::fill_waystation(copy,31339,s.x-3,s.y+8,s.z-3);
    int used=0;bool ward=false;
    for(size_t i=0;i<e.slots.size();++i){
        assert(e.slots[i].type==copy.slots[i].type&&e.slots[i].count==copy.slots[i].count);
        used+=!e.slots[i].is_empty();ward|=e.slots[i].type==B::Potion_Fireward&&e.slots[i].count==1;
    }
    assert(used==4&&ward);
    ++connected;
 }
 assert(legacy>850&&extra>290&&connected==extra);
 std::cout<<"PASS "<<connected<<" distinct waystations with continuous walkable entries and deterministic loot\n";

    // The fortress crop is mature, has soul sand immediately below it, and
    // never replaces the entrance or chest. Existing waystations are untouched.
    const Nether_Structures::Site citadel{0,80,0,0,Nether_Structures::Kind::Citadel};
    unsigned plants=0;
    for(int z:{-4,4})for(int x=-9;x<=9;++x){
        const auto b=Nether_Structures::block_at(citadel,x,82,z);
        if(b==B::Nether_Wart_3){
            assert(Nether_Structures::block_at(citadel,x,81,z)==B::Soul_Sand);
            ++plants;
        }
    }
    assert(plants>=10&&plants<=20);
    assert(Nether_Structures::block_at(citadel,0,82,0)==B::Chest);
    assert(Nether_Structures::block_at(citadel,0,82,8)==B::Air);
    unsigned sources=0;
    for(unsigned seed=0;seed<1200;++seed){
        auto cache=Block_Entity::make(Block_Entity_Type::Chest);
        Nether_Loot::fill(cache,seed,4,81,-2);
        bool has=false;
        for(const auto& item:cache.slots)if(item.type==B::Nether_Wart){assert(item.count>=3&&item.count<=7);has=true;}
        sources+=has;
    }
    assert(sources>170&&sources<300);
}
