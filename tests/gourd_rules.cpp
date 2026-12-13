#include "world/crafting/Gourd_Rules.h"
#include "world/crafting/Crop_Manager.h"
#include "world/structures/Mine_Loot.h"
#include <cassert>
int main(){
    using namespace Gourd_Rules;
    static_assert(Crop_Manager::fruit_of(Crop_Kind::Pumpkin)==B::Pumpkin);
    static_assert(Crop_Manager::stem_seed(Crop_Kind::Melon)==B::Melon_Seeds);
    static_assert(Crop_Manager::fruit_of(Crop_Kind::Wheat)==B::Air);
    std::array<Neighbor,4> a{{{B::Air,B::Dirt,true,false},{B::Air,B::Grass,true,false},
        {B::Water,B::Dirt,true,false},{B::Air,B::Stone,true,false}}};
    assert(select(a,B::Pumpkin,0)==0u);
    assert(select(a,B::Pumpkin,1)==1u);
    assert(select(a,B::Pumpkin,2)==0u);
    a[0].player=true;
    assert(select(a,B::Pumpkin,0)==1u);
    a[1].above=B::Cake;assert(!select(a,B::Pumpkin,0));
    a[1].above=B::Air;a[3].above=B::Pumpkin;assert(!select(a,B::Pumpkin,1));
    assert(select(a,B::Melon,1)==1u);
    a[3].loaded=false;assert(!select(a,B::Melon,1));
    unsigned pumpkin=0,melon=0,both=0;
    for(unsigned seed=0;seed<1000;++seed){
        Block_Entity e;e.type=Block_Entity_Type::Chest;e.slots.resize(Block_Entity_Slots::chest);
        Mine_Loot::fill(e,seed,15,32,-10);
        unsigned pn=0,mn=0,other=0;
        for(const auto& s:e.slots){
            if(s.type==B::Pumpkin_Seeds){assert(s.count>=1&&s.count<=3);++pn;}
            else if(s.type==B::Melon_Seeds){assert(s.count>=1&&s.count<=3);++mn;}
            else if(!s.is_empty())++other;
        }
        assert(other>=3&&other<=7&&pn<=1&&mn<=1);
        pumpkin+=pn;melon+=mn;both+=pn&&mn;
    }
    assert(pumpkin>230&&pumpkin<430&&melon>230&&melon<430&&both>70);
}
