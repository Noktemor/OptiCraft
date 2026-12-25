#pragma once
#include <algorithm>
#include <cmath>

namespace Canine_Pose {
// Dog and wolf are authored with opposite longitudinal tail axes.
inline float tail_pitch(float hp,float max_hp,bool rear_positive_z){
    const float health=max_hp>0.f?std::clamp(hp/max_hp,0.f,1.f):0.f;
    const float angle=45.f*(1.f-health);
    return rear_positive_z?angle:-angle;
}
inline constexpr float shake_duration=.85f;
struct State {
    bool wet=false,pending=false;
    float shake_left=0.f;
    void observe(bool now) noexcept {
        if(now){wet=true;pending=false;shake_left=0.f;return;}
        if(wet){wet=false;pending=true;}
    }
    bool tick(float dt,bool resting) noexcept {
        if(!resting){if(shake_left>0.f){shake_left=0.f;pending=true;}return false;}
        if(pending&&!wet){pending=false;shake_left=shake_duration;return true;}
        shake_left=std::max(0.f,shake_left-dt);return false;
    }
    float roll()const noexcept {
        if(shake_left<=0.f)return 0.f;
        const float p=std::clamp(1.f-shake_left/shake_duration,0.f,1.f);
        return 17.f*std::sin(6.f*2.f*3.14159265f*p)*std::sin(3.14159265f*p);
    }
};
}
