#pragma once

#include "world/blocks/Block_Types.h"
#include <array>

namespace Wool_Carpet {
inline constexpr unsigned first=1140,last=1153;
constexpr int palette_index(Block_Types type) {
    const auto id=static_cast<unsigned>(type);
    if(id==412)return 0; // legacy white
    if(id==413)return 1; // legacy red
    return id>=first&&id<=last?int(id-first)+2:-1;
}
constexpr bool is(Block_Types type){return palette_index(type)>=0;}
inline constexpr std::array<const char*,16> labels{{
    "carpet.white","carpet.red","carpet.orange","carpet.magenta",
    "carpet.light_blue","carpet.yellow","carpet.lime","carpet.pink",
    "carpet.gray","carpet.light_gray","carpet.cyan","carpet.purple",
    "carpet.blue","carpet.brown","carpet.green","carpet.black"
}};
}
