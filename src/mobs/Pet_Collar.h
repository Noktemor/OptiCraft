#pragma once
#include "mobs/Aquatic_Kind.h"
#include "entities/animals/Sheep_Fleece.h"
#include <cstdint>
#include <string>
namespace Pet_Collar {
inline constexpr uint8_t default_color=14, none=255;
constexpr bool canine(Aquatic::Kind k) noexcept {return k==Aquatic::Kind::Dog||k==Aquatic::Kind::Wolf;}
constexpr bool valid(unsigned color) noexcept {return color<Sheep_Fleece::count;}
constexpr bool valid_for(Aquatic::Kind k,unsigned color) noexcept {
    return canine(k)?valid(color):color==default_color;
}
constexpr int dye(Block_Types item) noexcept {return Sheep_Fleece::dye_color(item);}
inline std::string model(Aquatic::Kind k,unsigned color) {
    if(!canine(k)||!valid(color))return {};
    return std::string("assets/mobs/collars/")+(k==Aquatic::Kind::Dog?"dog/":"wolf/")+std::to_string(color)+".glb";
}
}
