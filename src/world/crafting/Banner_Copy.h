#pragma once
#include "world/blocks/Banner_Rules.h"
#include "world/survey/Survey_Copy.h"
#include "entities/player/Item_Stack_Transfer.h"

namespace Banner_Copy {
using Plan=Survey_Copy::Plan;
// Four original heraldic designs, each with 16 base colors. The source
// pattern and its name are immutable; blanks of other colors or with their
// own name are never silently consumed. No new items or save metadata.
inline std::optional<Plan> plan(std::span<const Item_Stack> grid) noexcept {
    auto source=grid.size(),blank=grid.size();
    int color=-1;
    for(std::size_t i=0;i<grid.size();++i){
        const auto& item=grid[i];
        if(item.is_empty())continue;
        if(!Banner_Rules::is_banner(item.type)||item.count>64)return {};
        const unsigned offset=unsigned(item.type)-Banner_Rules::first;
        const int base=int(offset%Banner_Rules::colors);
        if(color>=0&&color!=base)return {};
        color=base;
        if(offset>=Banner_Rules::colors){
            if(source!=grid.size()||
               !Item_Stack_Transfer::same(Item_Stack_Transfer::unnamed(item,1),Item_Stack{item.type,1}))return {};
            source=i;
        }else{
            if(!Item_Stack_Transfer::same(item,Item_Stack{item.type,1}))return {};
            if(blank==grid.size())blank=i;
        }
    }
    if(source==grid.size()||blank==grid.size())return {};
    return Plan{source,blank};
}
inline Item_Stack output(std::span<const Item_Stack> grid,Plan copy) {
    try{auto result=grid[copy.source];result.count=1;return result;}
    catch(const std::bad_alloc&){return {};}
}
template<class Grid> void pay(Grid& grid,Plan copy) noexcept {
    auto& blank=grid[copy.blank];
    if(--blank.count<=0)blank={};
}
}
