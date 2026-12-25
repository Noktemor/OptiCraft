#pragma once
#include <cmath>
#include <cstdint>
namespace Bat_Rules {
inline constexpr float height=.52f, radius=.48f, margin=.035f;
inline constexpr float wake_distance=4.f;
inline constexpr int max_spawn_block_light=3;
inline bool cave_spawn(int roof_y,int sea_level,uint8_t packed,bool clear,bool solid_roof) noexcept {
    return roof_y<=sea_level&&clear&&solid_roof&&(packed>>4)==0&&(packed&15)<=max_spawn_block_light;
}
inline float hang_y(int roof_y) noexcept {return float(roof_y)-height-margin;}
inline int roof_at(float feet_y) noexcept {return int(std::floor(feet_y+height+margin+.045f));}
inline bool may_hang(bool solid_roof,bool clear,float feet_y,int roof_y,float player_d2,float panic) noexcept {
    return solid_roof&&clear&&panic<=0.f&&player_d2>wake_distance*wake_distance&&
           std::abs(feet_y-hang_y(roof_y))<=.09f;
}
}
