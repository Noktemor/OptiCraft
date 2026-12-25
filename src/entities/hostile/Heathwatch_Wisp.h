#pragma once
#include <glm/glm.hpp>
#include <cstdint>
namespace Heathwatch_Wisp {
inline constexpr unsigned pack=2,global_cap=8,life_ticks=600,summon_cooldown=300;
inline constexpr float approach_speed=3.35f,attack_range=1.02f;
inline constexpr unsigned windup=7,recovery=24;
inline constexpr bool may_summon(unsigned owned,unsigned active,unsigned cooldown) noexcept {
    return owned==0&&active+pack<=global_cap&&!cooldown;
}
inline glm::vec3 target(glm::vec3 player) noexcept {return player+glm::vec3(0,.65f,0);}
}
