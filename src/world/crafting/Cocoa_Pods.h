#pragma once
#include "world/blocks/Block_Types.h"
#include <array>

namespace Cocoa_Pods {
using B=Block_Types;
inline constexpr int mature_age=2;
inline constexpr std::array<glm::ivec3,4> directions{{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};
inline constexpr bool pod(B b) {
    return b>=B::Cocoa_Pod_First&&b<=B::Cocoa_Pod_Last;
}
inline constexpr int index(B b) {return int(b)-int(B::Cocoa_Pod_First);}
inline constexpr int age(B b) {return pod(b)?index(b)/4:-1;}
inline constexpr unsigned facing(B b) {return unsigned(index(b))&3u;}
inline constexpr B block(int stage,unsigned direction) {
    return static_cast<B>(int(B::Cocoa_Pod_First)+4*stage+int(direction&3u));
}
inline constexpr glm::ivec3 support(glm::ivec3 pos,B b){return pos-directions[facing(b)];}
inline constexpr int direction(glm::ivec3 offset) {
    for(unsigned i=0;i<directions.size();++i)if(directions[i]==offset)return int(i);
    return -1;
}
inline constexpr int beans(B b) {
    return pod(b)?(age(b)==mature_age?3:1):0;
}
}
