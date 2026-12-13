#pragma once
#include "world/blocks/Block_Types.h"

namespace Gourd_Carving {
constexpr uint8_t facing(int dx,int dz,float look_x,float look_z) noexcept {
    if(dx<0)return Block_Meta::facing_west;
    if(dx>0)return Block_Meta::facing_east;
    if(dz<0)return Block_Meta::facing_north;
    if(dz>0)return Block_Meta::facing_south;
    const float ax=look_x<0?-look_x:look_x,az=look_z<0?-look_z:look_z;
    return ax>az?(look_x>0?Block_Meta::facing_west:Block_Meta::facing_east)
                :(look_z>0?Block_Meta::facing_north:Block_Meta::facing_south);
}
inline constexpr int seed_count=4;

template<class Prepare,class Edit,class Publish,class Wear>
bool carve(bool survival,Prepare&& prepare,Edit&& edit,Publish&& publish,Wear&& wear) {
    if(survival&&!prepare())return false;
    if(!edit())return false;
    if(survival){publish();wear();}
    return true;
}
}
