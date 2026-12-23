#pragma once

#include "entities/player/Inventory.h"
#include <optional>
#include <span>

namespace Survey_Copy {
struct Plan {
    std::size_t source;
    std::size_t blank;
};

// Copy one at a time because active maps are unstackable. More blanks may be
// present; shift-click repeats and pays one blank per successfully placed copy.
inline std::optional<Plan> plan(std::span<const Item_Stack> grid) noexcept {
    auto source=grid.size(),blank=grid.size();
    for(std::size_t i=0;i<grid.size();++i) {
        const auto& item=grid[i];
        if(item.is_empty())continue;
        if(item.count!=1 || !valid_survey_ref(item))return {};
        if(item.type==k_filled_survey_map && source==grid.size()) source=i;
        else if(item.type==k_blank_survey_map) {
            if(blank==grid.size())blank=i;
        } else return {};
    }
    if(source==grid.size()||blank==grid.size())return {};
    return Plan{source,blank};
}
}
