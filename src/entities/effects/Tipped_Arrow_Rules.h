#pragma once
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Might_Brews.h"
#include "entities/effects/Weakness_Brews.h"
#include "entities/effects/Instant_Brews.h"

namespace Arrow_Ammo {
using B=Block_Types;
inline constexpr unsigned first=1024, last=first+unsigned(B::Lingering_Last)-unsigned(B::Lingering_First);
constexpr bool tipped(B type){return (unsigned(type)>=first&&unsigned(type)<=last)||Might_Brews::index(Might_Brews::arrows,type)>=0||Weakness_Brews::index(Weakness_Brews::arrows,type)>=0||Instant_Brews::index(Instant_Brews::arrows,type)>=0;}
constexpr bool arrow(B type){return type==B::Arrow||type==B::Beacon_Arrow||tipped(type);}
constexpr B tipped_from(B potion){
    if(const int i=Might_Brews::index(Might_Brews::lingering,potion);i>=0)return Might_Brews::arrows[i];
    if(const int i=Weakness_Brews::index(Weakness_Brews::lingering,potion);i>=0)return Weakness_Brews::arrows[i];
    if(const int i=Instant_Brews::index(Instant_Brews::lingering,potion);i>=0)return Instant_Brews::arrows[i];
    return potion>=B::Lingering_First&&potion<=B::Lingering_Last
        ? B(first+unsigned(potion)-unsigned(B::Lingering_First)):B::Air;
}
inline std::optional<Potion_Info> effect(B type){
    if(!tipped(type))return {};
    if(const int w=Weakness_Brews::index(Weakness_Brews::arrows,type);w>=0){
        auto potion=potion_of(Weakness_Brews::lingering[w]);
        if(potion)potion->duration*=Weakness_Brews::arrow_part_of_lingering;
        return potion;
    }
    if(const int i=Instant_Brews::index(Instant_Brews::arrows,type);i>=0)return potion_of(Instant_Brews::splashes[i]);
    const int i=Might_Brews::index(Might_Brews::arrows,type);
    auto potion=potion_of(i>=0?Might_Brews::lingering[i]:B(unsigned(B::Lingering_First)+unsigned(type)-first));
    if(potion)potion->duration*=.5f; // 1/8 of the ordinary drink effect
    return potion;
}
}
