#pragma once
#include "entities/effects/Status_Effects.h"

namespace Arrow_Ammo {
using B=Block_Types;
inline constexpr unsigned first=1024, last=first+unsigned(B::Lingering_Last)-unsigned(B::Lingering_First);
constexpr bool tipped(B type){return unsigned(type)>=first&&unsigned(type)<=last;}
constexpr bool arrow(B type){return type==B::Arrow||tipped(type);}
constexpr B tipped_from(B potion){
    return potion>=B::Lingering_First&&potion<=B::Lingering_Last
        ? B(first+unsigned(potion)-unsigned(B::Lingering_First)):B::Air;
}
inline std::optional<Potion_Info> effect(B type){
    if(!tipped(type))return {};
    auto potion=potion_of(B(unsigned(B::Lingering_First)+unsigned(type)-first));
    if(potion)potion->duration*=.5f; // 1/8 of the ordinary drink effect
    return potion;
}
}
