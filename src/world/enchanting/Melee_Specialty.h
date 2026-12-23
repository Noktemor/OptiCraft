#pragma once

#include "entities/hostile/Hostile_Kind.h"
#include "world/enchanting/Enchant_Catalog.h"

namespace Melee_Specialty {
enum class Family { Ordinary, Undead, Arthropod };

// Combat-only taxonomy. Do not infer from a model/name, reach, fire immunity,
// or poison resistance. In particular don't alter the existing potion rules.
constexpr Family family(Hostile_Kind kind) noexcept {
    using H=Hostile_Kind;
    switch(kind){
        case H::Zombie: case H::DuneWorn: case H::EmberScrapper:
        case H::Skeleton: case H::RimeArcher: case H::StormRider:
            return Family::Undead;
        case H::Spider: case H::MineSpinner: case H::RiftScarab: case H::StoneBorer:
            return Family::Arthropod;
        default:return Family::Ordinary;
    }
}
constexpr Family resident_family(bool cursed) noexcept {
    return cursed?Family::Undead:Family::Ordinary;
}
struct Strike {
    Family target=Family::Ordinary;
    int rank=0;
    constexpr float extra_damage() const noexcept {return 2.5f*rank;}
    constexpr float slow_seconds(bool damaging,bool survives) const noexcept {
        return target==Family::Arthropod&&rank&&damaging&&survives?.75f+.25f*rank:0.f;
    }
    constexpr explicit operator bool() const noexcept {return rank!=0;}
};
inline constexpr int slow_amplifier=3;
constexpr Strike choose(Family target,int dawn,int carapace,bool direct) noexcept {
    if(!direct||target==Family::Ordinary||dawn<0||dawn>Enchanting::maximum(Enchanting::Kind::Dawn_Sigil)||
       carapace<0||carapace>Enchanting::maximum(Enchanting::Kind::Carapace_Breaker)||(dawn&&carapace))return {};
    return {target,target==Family::Undead?dawn:carapace};
}
inline Strike for_swing(Family target,const Item_Stack& item,bool direct) {
    if(!direct||target==Family::Ordinary)return {};
    using K=Enchanting::Kind;
    const auto kind=target==Family::Undead?K::Dawn_Sigil:K::Carapace_Breaker;
    if(!Enchanting::level(item,kind)||!Enchanting::eligible(item,Enchanting::Eligible::Melee)||
       !Enchanting::supports(kind,item))return {};
    return choose(target,Enchanting::level(item,K::Dawn_Sigil),
                  Enchanting::level(item,K::Carapace_Breaker),direct);
}
}
