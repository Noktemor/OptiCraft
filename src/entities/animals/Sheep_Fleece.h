#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>

namespace Sheep_Fleece {
// Stable ids in the existing OptiCraft dye palette: white is always zero.
inline constexpr uint8_t count=16;
inline constexpr std::array<Block_Types,count> wool_items{
    Block_Types::White_Wool,Block_Types(463),Block_Types(464),Block_Types(465),
    Block_Types(466),Block_Types(467),Block_Types(468),Block_Types(469),
    Block_Types(470),Block_Types(471),Block_Types(472),Block_Types(473),
    Block_Types(474),Block_Types(475),Block_Types(262),Block_Types(476)
};
constexpr int dye_color(Block_Types item) noexcept {
    // Traditional source materials are also valid pigments directly.
    if(item==Block_Types::Bone_Meal)return 0;
    if(item==Block_Types::Lapis_Lazuli)return 11;
    if(item==Block_Types::Cocoa_Beans)return 12;
    if(item==Block_Types::Soot_Ink)return 15;
    const unsigned id=unsigned(item);
    return id>=447&&id<447+count?int(id-447):-1;
}
// Natural coat roles use one uniform roll: white 81.836%, black / gray /
// light gray 5% each, brown 3%, pink 0.164%. Other colors require dye/breeding.
inline constexpr unsigned natural_roll_count=50000;
constexpr uint8_t natural(unsigned roll) noexcept {
    roll%=natural_roll_count;
    if(roll<2500)return 15;
    if(roll<5000)return 7;
    if(roll<7500)return 8;
    if(roll<9000)return 12;
    if(roll<9082)return 6;
    return 0;
}
constexpr Block_Types wool(uint8_t color) noexcept {
    return wool_items[color<count?color:0];
}
// Traditional cross-colours where a dye mixing recipe exists; otherwise
// choose one of the two parents. Order of the pair does not matter.
constexpr uint8_t inherited(uint8_t a,uint8_t b,bool pick_second) noexcept {
    if(a>b){const auto tmp=a;a=b;b=tmp;pick_second=!pick_second;}
    if(a==0&&b==11)return 3;
    if(a==0&&b==13)return 5;
    if(a==0&&b==14)return 6;
    if(a==0&&b==15)return 7;
    if(a==0&&b==7)return 8;
    if(a==4&&b==14)return 1;
    if(a==11&&b==13)return 9;
    if(a==11&&b==14)return 10;
    if(a==6&&b==10)return 2;
    return pick_second?b:a;
}
}
