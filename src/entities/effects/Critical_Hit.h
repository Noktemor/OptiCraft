#pragma once
#include <cmath>
namespace Critical_Hit {
inline constexpr float factor=1.5f;
inline bool descent(bool supported,bool free_body,float vertical_speed,float fall_distance)noexcept{
    return !supported&&free_body&&std::isfinite(vertical_speed)&&std::isfinite(fall_distance)&&
           vertical_speed<-.05f&&fall_distance>.01f;
}
inline bool eligible(bool falling,bool sprinting,bool survival,bool direct,bool alive)noexcept{
    return falling&&!sprinting&&survival&&direct&&alive;
}
inline float damage(float base,bool critical)noexcept{return critical?base*factor:base;}
}
