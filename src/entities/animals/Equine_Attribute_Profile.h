#pragma once
#include "entities/animals/Equine_Jump_Profile.h"
namespace Equine_Attribute_Profile {
// Packed independent grades: 0 is the standard legacy/spectral profile;
// 1..25 encode a speed grade and a health grade, each from 1 through 5.
constexpr bool valid(unsigned profile) noexcept {return profile<=25;}
constexpr uint8_t pack(unsigned speed,unsigned health) noexcept {
    return uint8_t(1u+(Equine_Jump_Profile::effective(speed)-1u)*5u+
                       Equine_Jump_Profile::effective(health)-1u);
}
constexpr unsigned speed_grade(unsigned profile) noexcept {return profile&&valid(profile)?(profile-1u)/5u+1u:3u;}
constexpr unsigned health_grade(unsigned profile) noexcept {return profile&&valid(profile)?(profile-1u)%5u+1u:3u;}
constexpr float speed_scale(unsigned profile) noexcept {return 1.f+.1f*float(int(speed_grade(profile))-3);}
constexpr float maximum_health(float base,unsigned profile) noexcept {
    constexpr float delta[]{-5.f,-2.f,0.f,4.f,8.f};
    return base+delta[health_grade(profile)-1u];
}
template<class RNG> uint8_t sample(RNG& rng){
    const auto speed=Equine_Jump_Profile::sample(rng),health=Equine_Jump_Profile::sample(rng);
    return pack(speed,health);
}
template<class RNG> uint8_t inherit(unsigned a,unsigned b,RNG& rng){
    const auto speed=Equine_Jump_Profile::inherit(speed_grade(a),speed_grade(b),rng);
    const auto health=Equine_Jump_Profile::inherit(health_grade(a),health_grade(b),rng);
    return pack(speed,health);
}
}
