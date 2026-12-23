#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
namespace Rift_Watch {
inline constexpr auto sigil=Block_Types::Rift_Watch_Sigil;
inline constexpr auto trophy=Block_Types::Rift_Watch_Core;
inline constexpr float reach=5.f, keep_return_clear=24.f;
inline constexpr float max_health=144.f, half_width=1.12f, height=3.60f;
inline constexpr float threat_range=11.5f;
inline constexpr float local_radius=3.35f, aimed_radius=2.20f;
inline constexpr float windup=1.10f, impact=.25f;
inline constexpr int combat_xp=36;
enum class Admission { Busy, No_Arena, Started };
struct Tell {glm::vec3 center;float progress,radius;bool impact;};
// These are the same placement bounds used before the unrelated Challenge
// Seal was retired. They belong to the surviving Rift admission owner.
constexpr bool spawn_in_range(float dx,float dz) noexcept {
    const auto d2=dx*dx+dz*dz;
    return d2>=5.f*5.f&&d2<=8.f*8.f;
}
constexpr bool spawn_near_level(float feet,float floor_y) noexcept {
    const auto delta=feet-(floor_y+1.f);
    return delta>=-1.25f&&delta<=1.25f;
}
constexpr bool in_zone(glm::vec3 feet,glm::vec3 center,float radius) noexcept {
    const auto d=feet-center;
    return d.x>=-radius&&d.x<=radius&&d.z>=-radius&&d.z<=radius&&d.y>=-1.35f&&d.y<=1.35f;
}
constexpr bool ground(Block_Types type) noexcept {
    return type==Block_Types::End_Stone||type==Block_Types::End_Stone_Bricks;
}
}
