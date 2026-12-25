#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Furnace.h"
#include "world/portals/Portal_Ignition.h"
#include "entities/player/Inventory.h"
#include "mobs/village/Village_Rules.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto& registry=Block_Registry::get_instance();
    ck(unsigned(B::Flint_And_Steel)==525&&unsigned(B::Dried_Kelp_Block)==528&&unsigned(B::Dried_Kelp)==1355,"permanent IDs");
    ck(registry.get_block_id("Lighter")==0&&registry.get_block_id("Flint And Steel")==525&&registry.get_block_id("Dried Kelp Block")==528,"single ignition item, ID reuse");
    ck(Portal_Ignition::is_ignition_item(B::Flint_And_Steel)&&!Portal_Ignition::is_ignition_item(B::Dried_Kelp_Block)&&get_block_props(B::Flint_And_Steel).max_durability==64,"ignition only 525");
    const auto& block=get_block_props(B::Dried_Kelp_Block);const auto& dried=get_block_props(B::Dried_Kelp);
    ck(block.is_solid&&!block.is_item&&block.max_durability==0&&dried.is_item&&dried.food_points==1,"solid 528 and edible kelp");
    auto recipe=[](std::initializer_list<B> in,B expected,unsigned count){
        std::array<Item_Stack,9> grid{};auto it=grid.begin();for(B b:in)*it++={b,1};
        auto* r=Recipe_Registry::get_instance().match(grid);return r&&r->output_type==expected&&r->output_count==count;
    };
    ck(recipe({B(1300),B::Iron_Ingot},B::Flint_And_Steel,1)&&!recipe({B::Iron_Ingot,B::Charcoal},B::Dried_Kelp_Block,1),"retired charcoal recipe not retained");
    ck(recipe({B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp,B::Dried_Kelp},B::Dried_Kelp_Block,1)&&recipe({B::Dried_Kelp_Block},B::Dried_Kelp,9),"9:1 crafting and unpack");
    auto& smelt=Smelting_Registry::get_instance();
    ck(smelt.find(B::Kelp)&&smelt.find(B::Kelp)->output==B::Dried_Kelp&&smelt.get_fuel_time(B::Dried_Kelp_Block)==200,"kelp recipe and fuel");
    auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);furnace.slots[0]={B::Kelp,21};furnace.slots[1]={B::Dried_Kelp_Block,1};
    for(int n=0;n<20;++n)ck(Furnace::tick(furnace,10.f,smelt).completed,"one block smelts twenty");
    ck(furnace.slots[2].type==B::Dried_Kelp&&furnace.slots[2].count==20&&furnace.slots[0].count==1&&furnace.slots[1].is_empty()&&!furnace.is_burning()&&!Furnace::tick(furnace,10.f,smelt).completed,"not twenty-one; exact fuel");
    const auto pool=Village::career_pool(Village::Profession::Cook,4);ck(pool.size()==1&&pool[0].cost==528&&pool[0].cost_count==10,"butcher aligned to real dried kelp block");
    std::cout<<"PASS retired ID528 ignition absent, 525 works; dried kelp 1355, crafting, fuel for 20, actual butcher offer.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
