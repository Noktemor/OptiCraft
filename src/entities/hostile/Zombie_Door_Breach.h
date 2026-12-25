#pragma once
#include <algorithm>
#include <optional>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"

// Only the registered sixteen wooden door variants; metal doors and trapdoors
// never participate. A target records both exact halves on the simulation owner.
namespace Zombie_Door_Breach {
constexpr bool wooden(Block_Types b) noexcept {
    const auto id=static_cast<unsigned>(b);
    return id>=267u&&id<=387u&&(id-267u)%8u==0u;
}
constexpr float seconds=6.f;
struct Target {
    glm::ivec3 lower{};
    Block_Types type=Block_Types::Air;
    uint8_t meta=0;
    bool operator==(const Target&) const =default;
};
struct State {
    std::optional<Target> target;
    float elapsed=0.f;
    bool advance(const std::optional<Target>& current,float dt) noexcept {
        if(!current){clear();return false;}
        if(target!=current){target=current;elapsed=0.f;}
        elapsed=std::min(seconds,elapsed+std::clamp(dt,0.f,.25f));
        return elapsed>=seconds-1e-4f;
    }
    void clear() noexcept {target.reset();elapsed=0.f;}
};
}
