#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <optional>
#include <string_view>
namespace Glazed_Tiles {
// Stable existing colored ceramic IDs: these accept an axial push but never adhesion/pulling.
inline constexpr unsigned first=768,last=783;
inline constexpr bool push_only(Block_Types type) noexcept{
    return unsigned(type)>=first&&unsigned(type)<=last;
}
inline constexpr std::array<std::string_view,16> java_names{
    "white_glazed_terracotta","orange_glazed_terracotta","magenta_glazed_terracotta","light_blue_glazed_terracotta",
    "yellow_glazed_terracotta","lime_glazed_terracotta","pink_glazed_terracotta","gray_glazed_terracotta",
    "light_gray_glazed_terracotta","cyan_glazed_terracotta","purple_glazed_terracotta","blue_glazed_terracotta",
    "brown_glazed_terracotta","green_glazed_terracotta","red_glazed_terracotta","black_glazed_terracotta"};
inline constexpr std::optional<Block_Types> java_alias(std::string_view name) noexcept{
    for(unsigned i=0;i<java_names.size();++i)if(name==java_names[i])return static_cast<Block_Types>(first+i);
    return {};
}
}
