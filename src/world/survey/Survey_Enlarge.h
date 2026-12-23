#pragma once
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/survey/Survey_Map.h"
#include <array>
#include <optional>
#include <span>

namespace Survey_Enlarge {
inline constexpr size_t centre=4;

inline bool ingredients(std::span<const Item_Stack> grid) noexcept {
    if(grid.size()!=9||grid[centre].type!=k_filled_survey_map||!valid_survey_ref(grid[centre]))return false;
    for(size_t i=0;i<grid.size();++i)if(i!=centre){
        const auto& s=grid[i];
        if(s.type!=Block_Types::Paper||s.is_empty()||!valid_survey_ref(s))return false;
    }
    return true;
}

inline Item_Stack preview(std::span<const Item_Stack> grid,const Survey_Map::Store& maps,unsigned dim) {
    if(!ingredients(grid)||!maps.can_enlarge(grid[centre].survey_id,dim))return {};
    auto out=grid[centre];
    out.survey_id=maps.stage_id();return out;
}

class Displayed_Offer {
public:
    void clear() noexcept {grid_.reset();}
    uint64_t remember(std::span<const Item_Stack> grid,const Survey_Map::Store& maps,unsigned dim) {
        if(!ingredients(grid)||!maps.can_enlarge(grid[centre].survey_id,dim)){clear();return 0;}
        const auto id=maps.stage_id();
        if(matches(grid,id,dim))return serial_;
        try{
            std::array<Item_Stack,9> copy;
            std::copy(grid.begin(),grid.end(),copy.begin());
            grid_=std::move(copy);next_=id;dimension_=dim;
            if(++serial_==0)++serial_;
            return serial_;
        }catch(const std::bad_alloc&){clear();return 0;}
    }
    // Pay exactly once, after both the new record and the player's output
    // destination have accepted the handoff. Never issue preview identities.
    uint32_t take(std::span<Item_Stack> grid,Survey_Map::Store& maps,unsigned dim,
                  Item_Stack& cursor,Inventory& bag,bool shift,uint64_t token) {
        if(!token||token!=serial_||!matches(grid,maps.stage_id(),dim)||
           !ingredients(grid)||!maps.can_enlarge(grid[centre].survey_id,dim)||(!shift&&!cursor.is_empty()))return 0;
        const auto source=grid[centre].survey_id,next=next_;
        try{
            auto result=grid[centre];
            result.survey_id=next;
            if(!maps.try_enlarge(next,source,dim,[&]{
                if(shift){if(!bag.try_add_stack_exact(result))return false;}
                else cursor=std::move(result);
                for(auto& item:grid)if(--item.count==0)item={};
                return true;
            }))return 0;
        }catch(const std::bad_alloc&){return 0;}
        clear();return next;
    }

private:
    std::optional<std::array<Item_Stack,9>> grid_;
    uint64_t serial_=0;
    unsigned dimension_=0;
    uint32_t next_=0;
    bool matches(std::span<const Item_Stack> current,uint32_t next,unsigned dim) const noexcept {
        if(!grid_||current.size()!=grid_->size()||next!=next_||dim!=dimension_)return false;
        for(size_t i=0;i<current.size();++i){
            const auto& saved=(*grid_)[i];const auto& live=current[i];
            if(saved.count!=live.count||!Item_Stack_Transfer::same(saved,live))return false;
        }
        return true;
    }
};
}
