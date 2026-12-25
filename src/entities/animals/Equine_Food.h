#pragma once
#include "world/blocks/Block_Types.h"

namespace Equine_Food {
using B=Block_Types;
struct Nutrition {float health=0.f,growth=0.f;};
constexpr Nutrition nutrition(B item) noexcept {
    switch(item){
        case B::Sugar:return {1.f,30.f};
        case B::Wheat:return {2.f,20.f};
        case B::Apple:return {3.f,60.f};
        case B::Golden_Carrot:return {4.f,60.f};
        case B::Golden_Apple:case B::Enchanted_Golden_Apple:return {10.f,240.f};
        default:return {};
    }
}
// Original OptiCraft breeding foods are retained, including horse meat.
constexpr bool legacy_breeding(B item) noexcept {
    return item==B::Raw_Horse_Meat||item==B::Wheat||item==B::Carrot||item==B::Golden_Carrot;
}
constexpr bool golden_apple(B item) noexcept {
    return item==B::Golden_Apple||item==B::Enchanted_Golden_Apple;
}
constexpr bool hybrid_food(B item) noexcept {
    return item==B::Golden_Carrot||golden_apple(item);
}
constexpr bool accepts(B item) noexcept {
    return legacy_breeding(item)||nutrition(item).health>0.f;
}
}
