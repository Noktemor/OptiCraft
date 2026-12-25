#include "world/crafting/Smelting.h"
#include "world/crafting/Furnace.h"
#include "world/crafting/Recipe.h"
#include "world/blocks/Block_Entity.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool x,const char* m){if(!x)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto nugget=B(1326),gold=B(1066);
    ck(get_block_props(nugget).is_item&&max_stack_for(nugget)==64&&get_block_props(nugget).uv_icon!=get_block_props(gold).uv_icon,"iron nugget registered distinct sprite");
    ck(Localization::get().set_language("ru")&&make_hud_slot({nugget,1}).name=="Железный самородок","Russian label");
    const auto& recipes=Recipe_Registry::get_instance();
    auto match=[&](std::array<B,9> in,B expected,int count){
        std::array<Item_Stack,9> grid{};for(size_t i=0;i<9;++i)if(in[i]!=B::Air)grid[i]={in[i],1};
        const auto r=recipes.match(grid);return r&&r->output_type==expected&&r->output_count==count;
    };
    std::array<B,9> grid{};grid.fill(nugget);
    ck(match(grid,B::Iron_Ingot,1)&&match({B::Iron_Ingot},nugget,9),"iron compression roundtrip");
    grid.fill(gold);ck(match(grid,B::Gold_Ingot,1)&&match({B::Gold_Ingot},gold,9),"gold unchanged");
    const auto& smelt=Smelting_Registry::get_instance();
    const std::array<std::pair<B,B>,15> cases{{
        {B(92),nugget},{B(93),nugget},{B(94),nugget},{B(95),nugget},{B(96),nugget},
        {B(102),nugget},{B(103),nugget},{B(104),nugget},{B(105),nugget},{B(1234),nugget},
        {B(152),gold},{B(153),gold},{B(154),gold},{B(155),gold},{B(1235),gold}
    }};
    for(auto [item,out]:cases){
        const auto* r=smelt.find(item);ck(r&&r->output==out&&r->time_seconds==10.f&&r->output_count==1,"exact equipment recipe");
        auto oven=Block_Entity::make(Block_Entity_Type::Furnace);
        oven.slots[0]={item,1};if(get_block_props(item).max_durability>0){oven.slots[0].damage=get_block_props(item).max_durability-1;oven.slots[0].enchant_durability=1;}
        oven.slots[1]={B::Charcoal,1};oven.slots[2]={out,64};
        ck(!Furnace::tick(oven,10.f,smelt).ignited&&oven.slots[0].type==item&&oven.slots[1].count==1,"full output refuses consumption and fuel");
        oven.slots[2]={};
        ck(Furnace::tick(oven,9.f,smelt).ignited&&oven.slots[0].type==item&&oven.slots[2].is_empty(),"no premature output");
        ck(Furnace::tick(oven,1.f,smelt).completed&&oven.slots[0].is_empty()&&oven.slots[2].type==out&&oven.slots[2].count==1&&oven.slots[2].damage==0&&oven.slots[2].enchant_durability==0,"exact clean nugget from worn equipment");
        ck(!Furnace::tick(oven,10.f,smelt).completed&&oven.slots[2].count==1,"no duplicate");
    }
    for(auto item:{B(97),B(83),B(1236),B::Iron_Bucket,B::Shears})ck(!smelt.find(item),"unrelated equipment not melted");
    std::cout<<"PASS iron/gold nugget roundtrip, 15 exact equipment recipes, full output protection and actual worn item furnace processing.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
