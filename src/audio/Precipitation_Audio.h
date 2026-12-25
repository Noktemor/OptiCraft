#pragma once
#include "world/decoration/Precipitation_Type.h"
#include <algorithm>
namespace Precipitation_Audio {
using Precipitation_Climate::Kind;
class Cache {
    Kind kind_=Kind::None;
    float left_=0.f;
public:
    void reset() noexcept{kind_=Kind::None;left_=0.f;}
    template<class Query> Kind update(float dt,bool weather_known,Query&& query){
        if(!weather_known){reset();return kind_;}
        left_-=std::max(0.f,dt);
        if(left_<=0.f){kind_=query();left_=.5f;}
        return kind_;
    }
};
struct Mix {float rain,storm;};
inline constexpr Mix mix(Kind kind,float open) noexcept{
    return {kind==Kind::Rain?open:0.f,kind==Kind::None?0.f:open};
}
}
