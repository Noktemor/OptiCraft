#include "world/crafting/Leather_Wash.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static bool eq(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    unsigned tests=0;
    for(auto t:{B::Leather_Helmet,B::Leather_Chestplate,B::Leather_Leggings,B::Leather_Boots})
        for(unsigned color:{0x01000000u,0x01ffffffu,0x01ac1277u})
            for(uint8_t level=0;level<8;++level){
                Item_Stack item{t,1,4};item.leather_color=color;item.custom_name="Old gear";item.enchant_protection=1;item.anvil_work=2;
                const auto before=item;int writes=0;uint8_t next=255;
                ck(!Leather_Wash::commit(item,level,[&](uint8_t l){++writes;next=l;return false;})&&eq(item,before),"failure no armor mutation");
                const bool wet=level>=1&&level<=3;
                ck(writes==int(wet),"only water requests commit");
                writes=0;
                const bool done=Leather_Wash::commit(item,level,[&](uint8_t l){++writes;next=l;return true;});
                auto expect=before;if(wet)expect.leather_color=0;
                ck(done==wet&&writes==int(wet)&&eq(item,expect),"water exact color removal after commit");
                if(wet){ck(next==level-1,"one water level");ck(!Leather_Wash::commit(item,level-1,[&](uint8_t){++writes;return true;})&&writes==1,"clean item cannot consume again");}
                ++tests;
            }
    Item_Stack bad{B::Iron_Helmet,1};bad.leather_color=0x01010203u;
    ck(!Leather_Wash::commit(bad,3,[](uint8_t){throw std::runtime_error("invalid item edit");return true;}),"wrong material no edit");
    std::cout<<"PASS "<<tests<<" armor/pigment/level cases, failure preserved all fields; only water and one level consumed.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
