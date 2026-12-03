#pragma once
#include <algorithm>
#include <cmath>
namespace Effect_Perception {
// Preserve the original range at normal visibility. Concealed targets retain a
// fraction of the original detection radius. Do not grant vision through walls.
inline float range(float base, float visibility, float night_floor=0.f, float light=1.f) {
    base=std::max(0.f,base);
    const float boost=1.f+.5f*std::clamp(night_floor,0.f,1.f)*(1.f-std::clamp(light,0.f,1.f));
    return base*std::clamp(visibility,0.f,1.f)*boost;
}
inline float effective_light(unsigned packed,float daylight,int moon_floor) {
    const float sky=float((packed>>4)&15u)*std::clamp(daylight,0.f,1.f);
    return std::clamp(std::max({float(packed&15u),sky,float(moon_floor)}),0.f,15.f)/15.f;
}
inline bool concealed(float visibility) {return visibility<1.f;}
}
