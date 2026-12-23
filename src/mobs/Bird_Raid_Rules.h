#pragma once
#include "mobs/Bird_Riding_Pose.h"
#include <cstdint>

namespace Bird_Raid {
inline constexpr uint32_t night_interval=7;
inline constexpr unsigned retry_ticks=54;
inline constexpr float carrier_radius=.47f, top_from_seat=1.13f;
inline constexpr float foot_radius=.27f, glide_fall_speed=-2.65f;
inline constexpr unsigned max_hostiles_at_admission=127;
constexpr bool night_due(uint32_t seed,int day,int claimed_day) noexcept {
    if(day<0||day<=claimed_day)return false;
    const auto phase=(seed*0x85ebca6bu)%night_interval;
    return (uint32_t(day)%night_interval+phase)%night_interval==0;
}
constexpr bool eligible(bool enabled,bool survival,bool alive,bool night,int moon_floor,uint32_t seed,int day,int last) noexcept {
    return enabled&&survival&&alive&&night&&moon_floor<=3&&night_due(seed,day,last);
}
constexpr uint64_t identity(uint32_t seed,int day) noexcept {
    return (uint64_t(seed^0x80000000u)<<32u)|uint64_t(uint32_t(day)+1u);
}
inline glm::vec3 bird_at(glm::vec3 rider,float yaw) noexcept {
    return rider-Bird_Riding_Pose::anchor(glm::vec3(0.f),yaw);
}
constexpr float fall_speed(float velocity,bool carried,bool liquid) noexcept {
    return carried&&!liquid&&velocity<glide_fall_speed?glide_fall_speed:velocity;
}
} // namespace Bird_Raid
