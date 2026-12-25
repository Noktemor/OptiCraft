#pragma once
#include "world/blocks/Block_Types.h"
#include "entities/animals/Equine_Food.h"
#include <cstdint>
#include <optional>

namespace Equine {
enum class Kind : uint8_t { Horse=0, Donkey=1, Mule=2, Storm=3 };
constexpr bool valid(unsigned k) noexcept {return k<=unsigned(Kind::Storm);}
constexpr bool wild_kind(unsigned k) noexcept {return k<=unsigned(Kind::Mule);}
constexpr float visual_scale(Kind k) noexcept {return k==Kind::Storm?.87f:1.f;}
constexpr bool carries_pack(Kind kind) noexcept {return kind==Kind::Donkey||kind==Kind::Mule;}
constexpr bool fertile(Kind kind) noexcept {return kind==Kind::Horse||kind==Kind::Donkey;}
constexpr float pace(Kind kind) noexcept {return kind==Kind::Donkey?.77f:kind==Kind::Mule?.88f:1.f;}
constexpr const char* name(Kind kind) noexcept {return kind==Kind::Storm?"Storm Horse":kind==Kind::Mule?"Mule":kind==Kind::Donkey?"Pack Donkey":"Horse";}
constexpr const char* model(Kind kind) noexcept {
    return kind==Kind::Storm?"assets/mobs/storm_omen.glb":
           kind==Kind::Mule?"assets/mobs/pack_mule.glb":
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
    if(a.tamed&&b.tamed&&!a.ridden&&!b.ridden&&Equine_Food::hybrid_food(a.food)&&Equine_Food::hybrid_food(b.food))return Kind::Mule;
    return {};
}
}
