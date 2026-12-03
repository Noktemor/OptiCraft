#pragma once
#include <algorithm>
#include <cmath>
namespace Item_Use_Pose {
struct Pose { float x,y,size,angle; };
inline Pose sample(bool bow,float fraction){
    const float t=std::clamp(fraction,0.f,1.f),s=t*t*(3.f-2.f*t);
    if(bow)return {.78f-.19f*s,.85f-.18f*s,.30f+.04f*s,-.16f-.24f*s};
    const float lift=std::min(1.f,t*3.f),u=lift*lift*(3.f-2.f*lift);
    return {.80f-.29f*u,.87f-.20f*u+.014f*u*std::sin(t*25.132741f),.29f+.07f*u,-.10f-.65f*u};
}
}
