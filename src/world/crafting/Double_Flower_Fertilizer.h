#pragma once
#include "world/crafting/Double_Flower.h"
#include "utils/configs/Config_World.h"

namespace Double_Flower {
enum class Fertilizer_Action { Not_Applicable, Blocked, Retry, Grow, Duplicate };
struct Fertilizer_Plan {
    Fertilizer_Action action=Fertilizer_Action::Not_Applicable;
    glm::ivec3 base{};
    B lower=B::Air;
};
// Shared input policy for hand and dispenser. Missing sections are not air;
// an intact flower is required even when its upper cell is targeted.
template<class Read>
Fertilizer_Plan fertilizer_plan(glm::ivec3 target,B type,Read&& read) {
    using A=Fertilizer_Action;
    const auto grown=grown_from(type);
    if(grown==B::Air&&(!part(type)||grass_part(type))) {
        return {grass_part(type)?A::Blocked:A::Not_Applicable};
    }
    const auto bottom=grown!=B::Air?target:base(target,type);
    if(bottom.y<=Config::world_min_y||bottom.y>=Config::world_max_y)return {A::Blocked};
    const auto up=glm::ivec3(0,1,0);
    const auto ground=read(bottom-up),lo=read(bottom),hi=read(bottom+up);
    if(!ground||!lo||!hi)return {A::Retry};
    if(grown!=B::Air){
        if(*lo!=type||*hi!=B::Air||!soil_for(grown,*ground))return {A::Blocked};
        return {A::Grow,bottom,grown};
    }
    const auto lower=item(type);
    if(*lo!=lower||*hi!=other(lower)||!soil_for(lower,*ground))return {A::Blocked};
    return {A::Duplicate,bottom,lower};
}
}
