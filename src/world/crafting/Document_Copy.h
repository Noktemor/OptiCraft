#pragma once
#include "world/survey/Survey_Copy.h"
#include "world/crafting/Banner_Copy.h"
#include <new>

namespace Document_Copy {
using Plan=Survey_Copy::Plan;

// One immutable original plus one or more unused blank documents.
// A written draft is never treated as blank, even if its title is empty.
inline bool blank_draft(const Item_Stack& item) noexcept {
    if(item.type!=k_draft_book)return false;
    if(!item.book)return true;
    bool empty=true;
    return Player_Book::scan(*item.book,[&](unsigned,std::string_view part){empty&=part.empty();})&&empty;
}
inline std::optional<Plan> plan(std::span<const Item_Stack> grid) noexcept {
    if(auto map=Survey_Copy::plan(grid))return map;
    if(auto banner=Banner_Copy::plan(grid))return banner;
    auto source=grid.size(),blank=grid.size();
    for(size_t i=0;i<grid.size();++i){
        const auto& item=grid[i];
        if(item.is_empty())continue;
        if(!valid_book_payload(item)||item.leather_color)return {};
        if(item.type==k_signed_book&&source==grid.size()&&item.book&&
           Player_Book::generation(*item.book)<Player_Book::max_generation)source=i;
        else if(blank_draft(item)){
            if(blank==grid.size())blank=i;
        }else return {};
    }
    if(source==grid.size()||blank==grid.size())return {};
    return Plan{source,blank};
}
inline Item_Stack output(std::span<const Item_Stack> grid,Plan copy) {
    if(grid[copy.source].type==k_filled_survey_map)return grid[copy.source];
    if(Banner_Rules::is_banner(grid[copy.source].type))return Banner_Copy::output(grid,copy);
    try{
        auto content=Player_Book::copy(*grid[copy.source].book);
        if(!content)return {};
        Item_Stack result{k_signed_book,1};
        result.book=std::make_shared<const std::string>(std::move(*content));
        return result;
    }catch(const std::bad_alloc&){return {};}
}
template<class Grid> void pay(Grid& grid,Plan copy) noexcept {
    if(--grid[copy.blank].count<=0)grid[copy.blank]={};
}
}
