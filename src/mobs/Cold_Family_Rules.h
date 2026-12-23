#pragma once

#include <algorithm>
#include <cmath>

namespace Cold_Family {
inline constexpr float adult_hp=24.f, calf_hp=10.f;
inline constexpr unsigned local_limit=3;
inline constexpr float spacing=28.f, wake_distance=52.f, sleep_distance=64.f;
inline constexpr float notice=4.8f, release=6.5f, family_reach=8.f, home_limit=12.f;
inline constexpr float tell_time=1.15f, attack_interval=1.1f;
inline constexpr int guard_damage=3;

enum class Mode { Calm, Warning, Guard };
struct Observation {
    bool eligible=false, family_link=false;
    float calf_player=0, adult_calf=0, adult_home=0, player_home=0;
    bool adult_sees=false, calf_sees=false, can_hit=false;
};
struct Decision {
    Mode mode=Mode::Calm;
    bool warn=false, settle=false, hit=false;
};
struct Guard {
    Mode mode=Mode::Calm;
    float elapsed=0, cooldown=0;
    Decision step(Observation q,float dt) noexcept {
        dt=std::clamp(dt,0.f,.1f);
        cooldown=std::max(0.f,cooldown-dt);
        const bool link=q.eligible&&q.family_link&&q.adult_sees&&q.calf_sees&&
            q.adult_calf<=family_reach&&q.adult_home<=home_limit&&q.player_home<=home_limit;
        const bool threat=link&&q.calf_player<=(mode==Mode::Calm?notice:release);
        Decision out;
        if(!threat){
            out.settle=mode!=Mode::Calm;
            mode=Mode::Calm; elapsed=0;
        }else if(mode==Mode::Calm){
            mode=Mode::Warning; elapsed=0; out.warn=true;
        }else if(mode==Mode::Warning){
            elapsed+=dt;
            if(elapsed>=tell_time)mode=Mode::Guard;
        }else if(q.can_hit&&cooldown<=0.f){
            out.hit=true; cooldown=attack_interval;
        }
        out.mode=mode;
        return out;
    }
};
}
