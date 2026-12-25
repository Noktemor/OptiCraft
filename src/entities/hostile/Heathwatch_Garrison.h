#pragma once
#include "entities/hostile/Hostile_Kind.h"
#include <optional>
namespace Heathwatch_Garrison {
// Two durable defenders in the existing local cage radius. Temporary
// spell constructs never consume one of their slots.
inline constexpr unsigned quota=2;
struct Nearby {
    unsigned durable=0;
    bool weaver=false,guard=false;
    constexpr void observe(Hostile_Kind kind,bool alive) noexcept {
        if(!alive||kind==Hostile_Kind::HeathwatchWisp)return;
        ++durable;
        weaver|=kind==Hostile_Kind::HeathwatchWeaver;
        guard|=kind==Hostile_Kind::HeathwatchGuard;
    }
    constexpr std::optional<Hostile_Kind> choose()const noexcept {
        if(durable>=quota)return {};
        if(!weaver)return Hostile_Kind::HeathwatchWeaver;
        if(!guard)return Hostile_Kind::HeathwatchGuard;
        return {};
    }
};
}
