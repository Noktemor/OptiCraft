#pragma once
#include "world/crafting/Leather_Dye.h"
#include "world/blocks/Shield_Banner_Rules.h"

namespace Item_Decoration {
template<class Grid> std::optional<Item_Stack> shield_plan(const Grid& grid){
    const Item_Stack* shield=nullptr;Block_Types banner=Block_Types::Air;
    for(const auto& item:grid){
        if(item.is_empty())continue;
        if(item.type==Block_Types::Banded_Shield){
            if(shield||item.count!=1||item.coffer||item.book||item.survey_id||!valid_anvil_work(item)||
               !valid_leather_color(item)||!Enchanting::valid_attachment_ranks(item))return {};
            shield=&item;
        }else if(Banner_Rules::is_banner(item.type)){
            if(banner!=Block_Types::Air||!Item_Stack_Transfer::same(Item_Stack_Transfer::unnamed(item,1),Item_Stack{item.type,1}))return {};
            banner=item.type;
        }else return {};
    }
    if(!shield||banner==Block_Types::Air)return {};
    Item_Stack result=*shield;result.type=Shield_Banner::from_banner(banner);return result;
}
template<class Grid> std::optional<Item_Stack> plan(const Grid& grid){
    if(auto leather=Leather_Dye::plan(grid))return leather;
    return shield_plan(grid);
}
template<class Grid> void pay(Grid& grid) noexcept {Leather_Dye::pay(grid);}
}
