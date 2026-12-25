#pragma once
#include "mobs/Aquatic_Mob.h"
#include "entities/animals/Passive_Animal.h"
namespace Wild_Predation {
inline constexpr float sight=8.f,bite=1.5f,chase_scale=1.35f;
constexpr bool predator(Aquatic::Kind kind,bool tamed,bool baby) noexcept {
    return !tamed&&!baby&&(kind==Aquatic::Kind::Wolf||kind==Aquatic::Kind::Ocelot);
}
constexpr bool hunts(Aquatic::Kind hunter,Passive_Kind prey) noexcept {
    return (hunter==Aquatic::Kind::Wolf&&prey==Passive_Kind::Sheep)||
           (hunter==Aquatic::Kind::Ocelot&&prey==Passive_Kind::Chicken);
}
constexpr bool hunts(Aquatic::Kind hunter,Aquatic::Kind prey) noexcept {
    return hunter==Aquatic::Kind::Wolf&&prey==Aquatic::Kind::Rabbit;
}
constexpr float damage(Aquatic::Kind hunter) noexcept{return hunter==Aquatic::Kind::Wolf?4.f:3.f;}
namespace Wolf_Defense {
inline constexpr float anger_seconds=25.f,pack_radius=16.f,pack_height=10.f,contact=1.5f;
constexpr bool adult_wild(Aquatic::Kind kind,bool tamed,bool baby) noexcept{
    return kind==Aquatic::Kind::Wolf&&!tamed&&!baby;
}
inline bool nearby(glm::vec3 a,glm::vec3 b) noexcept{
    const auto d=a-b;
    return std::abs(d.y)<=pack_height&&d.x*d.x+d.z*d.z<=pack_radius*pack_radius;
}
}
}
