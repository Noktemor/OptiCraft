#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Celestial_Progress {
inline constexpr auto halo=static_cast<Block_Types>(1016);
inline constexpr auto mantle=static_cast<Block_Types>(1017);
inline constexpr auto amulet=static_cast<Block_Types>(1018);
inline constexpr float sun_night_power=2.5f;
inline constexpr float sun_relic_power=1.55f;

// Разгон выше обычного спринта повышает только входящий урон боссов;
// броня, поглощение и щит обрабатываются следующим, обычным слоем.
inline float incoming_factor(float speed,float normal_sprint) {
    if (!std::isfinite(speed)) return 1.f;
    return 1.f+std::clamp((speed-normal_sprint)*.06f,0.f,1.f);
}
inline int incoming_damage(int damage,float speed,float normal_sprint) {
    if (damage<=0) return 0;
    return std::max(1,static_cast<int>(std::lround(damage*incoming_factor(speed,normal_sprint))));
}

struct Progress {
    unsigned other_wins=0;
    bool sun_defeated=false;
    int moon_amulet_percent() const {return sun_defeated?100:5+2*int(std::min(20u,other_wins));}
    void note_player_win(bool sun,bool moon) {
        sun_defeated|=sun;
        if (!moon) other_wins=std::min(other_wins+1,20u);
    }
    std::uint32_t encode() const {return (sun_defeated?32u:0u)|std::min(20u,other_wins);}
    void restore(std::uint32_t value) {sun_defeated=(value&32u)!=0;other_wins=std::min(value&31u,20u);}
};
}
