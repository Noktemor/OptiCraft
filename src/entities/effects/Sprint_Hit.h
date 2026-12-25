#pragma once
#include "utils/configs/Config_Player.h"
#include <glm/glm.hpp>
#include <cmath>
namespace Sprint_Hit {
// The movement key alone is insufficient: a player against a wall, hungry,
// swimming, crouching or flying cannot acquire a running strike.
inline bool ready(bool requested,bool forward,bool ordinary_movement,int food,float speed)noexcept{
    return requested&&forward&&ordinary_movement&&food>6&&
           std::isfinite(speed)&&speed>Config::player_move_speed+.05f;
}
inline bool accepted(bool ready,bool survival,bool direct,bool alive,bool killed,float before,float after)noexcept{
    return ready&&survival&&direct&&alive&&!killed&&after<before;
}
inline glm::vec3 impulse(glm::vec3 attacker,glm::vec3 target,float ordinary)noexcept{
    auto away=target-attacker;away.y=0.f;
    const float length=glm::length(away);
    if(length<.001f)away={1,0,0};else away/=length;
    return away*(ordinary*1.75f);
}
}
