#pragma once

#include <glm/glm.hpp>
#include <cmath>
#include <cstdint>
#include <optional>

namespace Heathwatch_Weaver {
inline constexpr float cast_range=9.f;
inline constexpr float radius=1.30f;
inline constexpr float hit_height=.85f;
inline constexpr unsigned windup_ticks=19;
inline constexpr unsigned recovery_ticks=70;
inline constexpr unsigned impact_ticks=5;

enum class Event : uint8_t {None,Marked,Missed,Hit};
enum class Mark : uint8_t {None,Warning,Impact};

struct Cast {
    glm::vec3 center{};
    unsigned remaining=0,recovery=0,impact=0;

    Mark mark() const noexcept {return remaining?Mark::Warning:impact?Mark::Impact:Mark::None;}
    float progress() const noexcept {
        return remaining?1.f-float(remaining)/windup_ticks:float(impact)/impact_ticks;
    }
    bool contains(glm::vec3 feet)const noexcept {
        const auto d=feet-center;
        return d.x*d.x+d.z*d.z<=radius*radius&&std::abs(d.y)<=hit_height;
    }

    Event tick(bool enabled,std::optional<glm::vec3> candidate,bool supported,
               bool visible,glm::vec3 player) noexcept {
        if(recovery)--recovery;
        if(impact)--impact;
        if(!enabled){
            if(remaining){
                remaining=impact=0;
                recovery=recovery_ticks;
            }
            return Event::None;
        }
        if(remaining){
            if(--remaining)return Event::None;
            recovery=recovery_ticks;
            if(supported)impact=impact_ticks;
            return supported&&visible&&contains(player)?Event::Hit:Event::Missed;
        }
        if(!recovery&&candidate){
            center=*candidate;
            remaining=windup_ticks;
            return Event::Marked;
        }
        return Event::None;
    }
};

inline bool cast_distance(glm::vec3 caster,glm::vec3 target)noexcept {
    const auto d=target-caster;
    return d.x*d.x+d.z*d.z<=cast_range*cast_range&&std::abs(d.y)<=2.8f;
}
}
