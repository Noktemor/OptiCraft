#pragma once
#include "entities/effects/Status_Effects.h"
#include <utility>

namespace Potion_Drink {
// Prepare any allocating timed effect before the caller makes the inventory
// change. A failed item exchange cannot grant even one point of healing.
template<class Player,class Commit>
bool consume(Player& player,Block_Types type,Commit&& publish_inventory,bool damage_allowed=true) {
    const auto info=potion_of(type);
    if(!info||!is_drinkable(type)||!player.is_alive())return false;
    if(info->instant()){
        if(!publish_inventory())return false;
        const int hp=instant_health_delta(*info);
        if(hp>0)player.heal(hp);
        else if(hp<0&&damage_allowed)player.take_damage(-hp);
        return true;
    }
    auto next=player.effects();
    next.apply(info->effect,info->duration,info->amplifier);
    if(!publish_inventory())return false;
    player.effects()=std::move(next);
    return true;
}
}
