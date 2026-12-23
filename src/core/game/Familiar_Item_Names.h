#pragma once
#include "entities/player/Inventory.h"

// Presentation keys only. Recipe/catalog names and item IDs are permanent.
namespace Familiar_Item_Names {
inline constexpr const char* key(Block_Types type) noexcept {
    switch(type){
    case Block_Types::Wooden_Bowl:return "block.wooden_bowl";
    case Block_Types::Mushroom_Stew:return "block.mushroom_stew";
    case Block_Types::Forest_Stew:return "block.forest_stew";
    case k_blank_survey_map:return "survey.empty";
    case k_filled_survey_map:return "survey.title";
    default:return nullptr;
    }
}
}
