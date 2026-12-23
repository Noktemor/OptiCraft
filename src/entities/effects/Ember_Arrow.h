#pragma once

#include <cstdint>
#include <glm/glm.hpp>

class Chunk_Manager;
class Status_Effects;

namespace Ember_Arrow {
    inline constexpr unsigned pulses=4;
    enum class Shot : uint8_t { None, Player_Bow };

    constexpr bool valid_source(Shot tag,bool arrow,bool hostile,bool automated,bool guardian,bool rime,int count) noexcept {
        return tag==Shot::None||(tag==Shot::Player_Bow&&arrow&&!hostile&&!automated&&!guardian&&!rime&&count==1);
    }

    struct Ignition {
        Chunk_Manager* world=nullptr; // live caller only, never stored or serialized
        bool rainy=false;
        unsigned duration=pulses; // same bounded environment-owned counter for both player attack paths
        bool apply(Status_Effects& target,glm::vec3 feet,float height,bool innate=false) const noexcept;
    };

    // Once per existing environmental-fire tick. An unavailable body is
    // paused, and reaching water, rain or immunity removes all further doses.
    int pulse(Chunk_Manager& world,Status_Effects& target,glm::vec3 feet,float height,
              bool rainy,bool innate=false) noexcept;
}
