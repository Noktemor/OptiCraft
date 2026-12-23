#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Loot.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <tuple>

using B=Block_Types;
namespace F=Snow_Refuge;
using Key=std::tuple<int,int,int,B,uint8_t>;
static auto words(const Temple_Layout& l){
    std::vector<Key> out;
    for(const auto& q:l.blocks)out.emplace_back(q.x,q.y,q.z,q.type,q.meta);
    return out;
}
static Temple_Block at(const Temple_Layout& l,int x,int y,int z){
    for(const auto& q:l.blocks)if(q.x==x&&q.y==y&&q.z==z)return q;
    assert(false&&"expected explicitly authored geometry");
    return {};
}
int main() {
    assert(F::selected(1563216074u)&&!F::selected(1128767974u)&&F::selected(2695355516u));
    for(uint32_t seed:{65u,90u,1563216074u,2695355516u}){
        const auto normal=make_temple_layout(seed,false,Temple_Kind::SnowShelter);
        const auto refuge=make_temple_layout(seed,false,Temple_Kind::SnowShelter,true);
        assert(!normal.snow_refuge&&refuge.snow_refuge);
        assert(normal.chests.size()==1&&refuge.chests.size()==2);
        const auto front=temple_chest_lookup(refuge,26,6,22);
        assert(front&&!front->hidden&&!front->healing_stash);
        const auto stash=temple_chest_lookup(refuge,F::stash_x,F::stash_y,F::stash_z);
        assert(stash&&stash->healing_stash&&stash->hidden&&!stash->upper_prize);
        assert(!temple_chest_lookup(normal,F::stash_x,F::stash_y,F::stash_z));
        assert(at(refuge,F::hatch_x,F::hatch_y,F::hatch_z).type==F::hatch);
        assert(at(refuge,F::hatch_x,F::hatch_y,F::hatch_z).meta==(Block_Meta::facing_east|8u));
        for(int z=23;z<=26;++z){
            const int y=z-22;
            const auto stair=at(refuge,F::hatch_x,y,z);
            assert(stair.type==B::Spruce_Stairs&&stair.meta==Block_Meta::facing_south);
            assert(at(refuge,F::hatch_x,y-1,z).type==B::Deep_Stone);
            if(z!=26) assert(at(refuge,F::hatch_x,y+1,z).type==B::Air);
            if(z!=25) assert(at(refuge,F::hatch_x,y+2,z).type==B::Air);
        }
        for(int z=22;z<=26;++z)for(int y=1;y<=2;++y)assert(at(refuge,22,y,z).type==B::Air);
        assert(at(refuge,F::patient_x,F::patient_y-1,F::patient_z).type==F::patient_floor);
        assert(at(refuge,F::patient_x,F::patient_y,F::patient_z).type==B::Air);
        assert(at(refuge,F::patient_x,F::patient_y+1,F::patient_z).type==B::Air);
        for(int y=1;y<=2;++y){
            const auto door=at(refuge,F::room_door_x,y,F::room_door_z);
            assert(door.type==F::room_door&&door.meta==(y==2?8u:0u));
        }
        for(int y=1;y<=3;++y)for(int x=F::min_x;x<=F::max_x;++x){
            assert(at(refuge,x,y,F::min_z).type!=B::Air);
            assert(at(refuge,x,y,F::max_z).type!=B::Air);
        }
        // Existing house, public chest and every unrelated layout untouched.
        const auto a=words(normal), b=words(refuge);
        for(const auto& k:a) if(std::get<1>(k)>=6 && k!=Key{22,6,27,B::Air,0})
            assert(std::find(b.begin(),b.end(),k)!=b.end());
        for(const auto kind:{Temple_Kind::Legacy,Temple_Kind::JungleShrine,Temple_Kind::MarshHut,Temple_Kind::ForestLodge,Temple_Kind::Heathwatch})
            assert(words(make_temple_layout(seed,false,kind))==words(make_temple_layout(seed,false,kind,true)));
        Block_Entity chest;chest.type=Block_Entity_Type::Chest;chest.slots.resize(Block_Entity_Slots::chest);
        Temple_Loot::fill_detected(chest,seed,143,80,199,*stash);
        assert(chest.slots[3].type==B::Golden_Apple&&chest.slots[3].count==1);
        assert(chest.slots[11].type==B::Weakness_Splash&&chest.slots[11].count==1);
        assert(chest.slots[19].type==B::Weakness_Splash&&chest.slots[19].count==1);
        chest.slots[11]={};
        Temple_Loot::fill_detected(chest,seed,143,80,199,*stash);
        assert(chest.slots[11].is_empty());
    }
    std::cout<<"PASS dry-shell stair/landing, original above-floor/wall/other layouts and legal one-item stash slots\n";
}
