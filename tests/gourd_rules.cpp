#include "world/crafting/Gourd_Rules.h"
#include "world/crafting/Crop_Manager.h"
#include "world/generation/Flora_FP32.h"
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

    for(auto ground:{Soil_Blocks::coarse_dirt,Soil_Blocks::podzol}){
        for(auto fruit:{B::Pumpkin,B::Melon}){
            std::array<Neighbor,4> cells{};for(auto& c:cells)c={B::Air,B::Stone,true,false};
            cells[2].below=ground;assert(select(cells,fruit,0)==2u);
            cells[2].player=true;assert(!select(cells,fruit,0));
            cells[2].player=false;cells[1].loaded=false;assert(!select(cells,fruit,0));
        }
    }
    assert(melon_slices([](int a,int){return a;},0)==3);
    assert(melon_slices([](int,int b){return b;},0)==7);
    assert(melon_slices([](int,int b){return b;},3)==9);
    assert(melon_slices([](int,int b){return b;},1)==8);

    using Flora=Worldgen_FP32::Flora;
    Flora plants({});
    static_assert(Flora::F_M_Pumpkin==unsigned(B::Pumpkin)&&Flora::F_M_Melon==unsigned(B::Melon));
    assert(plants.floraGourd(1,Flora::F_B_Plains,Flora::F_M_Grass)==unsigned(B::Pumpkin));
    assert(plants.floraGourd(2,Flora::F_B_Jungle,Flora::F_M_Grass)==unsigned(B::Melon));
    assert(plants.floraGourd(1,Flora::F_B_Jungle,Flora::F_M_Grass)==0);
    assert(plants.floraGourd(2,Flora::F_B_Plains,Flora::F_M_Grass)==0);
    assert(plants.floraGourd(2,Flora::F_B_Jungle,Flora::F_M_Water)==0);
    unsigned pumpkinSites=0,melonSites=0;
    for(int z=-256;z<256;++z)for(int x=-256;x<256;++x){
        const auto site=plants.floraGourdSite(x,z,31337);
        if(site==0)continue;
        pumpkinSites+=site==1;melonSites+=site==2;
        const auto biome=site==1?Flora::F_B_Plains:Flora::F_B_Jungle;
        const auto expected=site==1?B::Pumpkin:B::Melon;
        const auto native=plants.floraRecord(x,z,31337,70,biome,Flora::F_M_Grass,255);
        assert(native.z||native.y==unsigned(expected));
    }
    assert(pumpkinSites>25&&melonSites>200&&melonSites>pumpkinSites);

    // Beetroot was counted as an ordinary supply by the old test. Check all
    // three crops independently, including repeated rolls and occupied slots.
    unsigned pumpkin=0,melon=0,beetroot=0,both=0,repeats=0;
    for(unsigned seed=0;seed<4000;++seed){
        auto e=Block_Entity::make(Block_Entity_Type::Chest);
        Mine_Loot::fill(e,seed,15,32,-10);
        unsigned pn=0,mn=0,bn=0,other=0;
        for(const auto& s:e.slots){
            if(s.is_empty())continue;
            switch(s.type){
                case B::Pumpkin_Seeds: ++pn; break;
                case B::Melon_Seeds: ++mn; break;
                case B::Beetroot_Seeds: ++bn; break;
                default:++other;continue;
            }
            assert(s.count>=2&&s.count<=4);
        }
        assert(other>=3&&other<=7&&pn+mn+bn<=4);
        pumpkin+=pn>0;melon+=mn>0;beetroot+=bn>0;both+=pn&&mn;
        repeats+=pn>1||mn>1||bn>1;
    }
    for(auto total:{pumpkin,melon,beetroot})assert(total>1100&&total<1450);
    assert(both>230&&both<430&&repeats>300);
}
