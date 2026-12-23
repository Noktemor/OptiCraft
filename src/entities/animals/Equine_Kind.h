#pragma once
#include "world/blocks/Block_Types.h"
#include <cstdint>
#include <optional>

namespace Equine {
enum class Kind : uint8_t { Horse=0, Donkey=1, Mule=2 };
constexpr bool valid(unsigned k) noexcept {return k<=unsigned(Kind::Mule);}
constexpr bool carries_pack(Kind kind) noexcept {return kind==Kind::Donkey||kind==Kind::Mule;}
constexpr bool fertile(Kind kind) noexcept {return kind==Kind::Horse||kind==Kind::Donkey;}
constexpr float pace(Kind kind) noexcept {return kind==Kind::Donkey?.77f:kind==Kind::Mule?.88f:1.f;}
constexpr const char* name(Kind kind) noexcept {return kind==Kind::Mule?"Mule":kind==Kind::Donkey?"Pack Donkey":"Horse";}
constexpr const char* model(Kind kind) noexcept {
    return kind==Kind::Mule?"assets/mobs/pack_mule.glb":
           kind==Kind::Donkey?"assets/mobs/pack_donkey.glb":"assets/mobs/horse.glb";
}

struct Parent {
    Kind kind;
    Block_Types food;
    bool ready,tamed,ridden;
};
constexpr std::optional<Kind> offspring(Parent a,Parent b) noexcept {
    // Preserve same-species feeding. Only the new hybrid has a stricter diet
    // and a tame, rider-free requirement. Neither parent may itself be a mule.
    if(!a.ready||!b.ready||!fertile(a.kind)||!fertile(b.kind))return {};
    if(a.kind==b.kind)return a.kind;
    const auto carrot=Block_Types::Golden_Carrot;
    if(a.tamed&&b.tamed&&!a.ridden&&!b.ridden&&a.food==carrot&&b.food==carrot)return Kind::Mule;
    return {};
}
}
