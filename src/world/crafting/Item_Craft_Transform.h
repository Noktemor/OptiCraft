#pragma once
#include "world/crafting/Item_Decoration.h"
#include "world/crafting/Craft_Repair.h"

// All one-per-occupied-cell transformations use the same preview and payment
// in hand crafting, workbenches and copper assemblers.
namespace Item_Craft_Transform {
template<class Grid> std::optional<Item_Stack> plan(const Grid& grid){
    if(auto decorated=Item_Decoration::plan(grid))return decorated;
    return Craft_Repair::plan(grid);
}
template<class Grid> void pay(Grid& grid) noexcept {Item_Decoration::pay(grid);}
}
