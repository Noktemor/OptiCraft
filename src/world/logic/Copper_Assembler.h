#pragma once

#include "world/blocks/Block_Entity.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Item_Craft_Transform.h"
#include "world/crafting/Banner_Copy.h"
#include "world/blocks/Cake_Rules.h"
#include <algorithm>
#include <array>

namespace Copper_Assembler {
inline int analog(const Block_Entity& e){
    if(e.type!=Block_Entity_Type::Copper_Assembler||e.slots.size()!=9)return 0;
    int used=0;
    for(size_t i=0;i<e.slots.size();++i)used+=e.assembler_disabled(i)||!e.slots[i].is_empty();
    return used;
}

// Read-only recipe match until the entire batch can be delivered. Publication
// may allocate or reject. After it succeeds, reducing the nine input stacks is
// no-throw, so an exception cannot duplicate an output or lose ingredients.
template<class Match,class Publish>
bool fire(Block_Entity& e,Match&& match,Publish&& publish){
    if(e.type!=Block_Entity_Type::Copper_Assembler||e.slots.size()!=9)return false;
    std::array<Item_Stack,9> grid;
    std::copy_n(e.slots.begin(),grid.size(),grid.begin());
    if(auto dye=Item_Craft_Transform::plan(grid)){
        if(!publish(std::span<const Item_Stack>(&*dye,1)))return false;
        Item_Craft_Transform::pay(e.slots);return true;
    }
    if(auto copy=Banner_Copy::plan(grid)){
        const auto result=Banner_Copy::output(grid,*copy);
        if(result.is_empty()||!publish(std::span<const Item_Stack>(&result,1)))return false;
        Banner_Copy::pay(e.slots,*copy);return true;
    }
    const Recipe* recipe=match(grid);
    if(!recipe||recipe->output_type==Block_Types::Air||recipe->output_count<=0||
       !Cake_Rules::valid_grid(recipe->output_type,grid))return true;
    std::array<Item_Stack,2> output{};
    output[0]={recipe->output_type,recipe->output_count};
    const bool cake=recipe->output_type==Block_Types::Cake;
    if(cake)output[1]={Block_Types::Iron_Bucket,3};
    if(!publish(std::span<const Item_Stack>(output.data(),cake?2:1)))return false;
    for(auto& s:e.slots)if(!s.is_empty()&&--s.count<=0)s={};
    return true;
}
}
