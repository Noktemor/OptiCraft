#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace Web_Contact {
inline constexpr auto block=static_cast<Block_Types>(961);
inline constexpr float walk_factor=.25f;
inline constexpr float downward_speed=.65f;
inline constexpr float upward_speed=1.3f;
inline float vertical(float velocity){return std::clamp(velocity,-downward_speed,upward_speed);}

template<class Read>
bool inside(int x,int z,float feet,float height,Read&& read){
    const int low=int(std::floor(feet+.02f)),high=int(std::floor(feet+height-.02f));
    for(int y=low;y<=high;++y)if(read(x,y,z)==block)return true;
    return false;
}
// First occupied cell on a downward sweep. Check only crossed cell tops,
// even if one fixed step would otherwise jump over a complete web block.
template<class Read>
std::optional<float> descending_into(int x,int z,float start,float end,Read&& read){
    for(int top=int(std::floor(start));float(top)>end;--top){
        const auto type=read(x,top-1,z);
        if(!type)return {};
        if(*type==block)return float(top)-.03f;
    }
    return {};
}
}
