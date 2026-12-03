#pragma once
#include "world/blocks/Block_Entity.h"
#include <cmath>
#include "entities/effects/Status_Effects.h"
namespace Infusion {
using B=Block_Types;
constexpr B glass=static_cast<B>(260);
inline B result(B base,B reagent){
    if(reagent==glass)return drink_variant(base);
    if(base==B::Alchemy_Base){switch(reagent){
      case B::Apple:return B::Potion_Regeneration; case B::Sugar:return B::Potion_Speed;
      case B::Feather:return B::Potion_Jump; case B::Slimeball:return B::Potion_Slowness;
      case B::Mushroom:return B::Potion_Poison; case B::Iron_Ingot:return B::Potion_Resistance;
      case B::Raw_Fish:return B::Potion_Breath;case B::Coal:return B::Potion_Fireward;case B::Rare_Mineral:return B::Potion_Veil;case B::Glow_Berry:return B::Potion_Night;
      default:return B::Air;}}
    if(reagent==B::Rift_Crystal)switch(base){
      case B::Potion_Regeneration:return B::Potion_Regeneration_II;case B::Potion_Speed:return B::Potion_Speed_II;
      case B::Potion_Jump:return B::Potion_Jump_II;case B::Potion_Slowness:return B::Potion_Slowness_II;
      case B::Potion_Poison:return B::Potion_Poison_II;case B::Potion_Resistance:return B::Potion_Resistance_II;
      case B::Potion_Breath:return B::Potion_Breath_II;case B::Potion_Fireward:return B::Potion_Fireward_II;case B::Potion_Veil:return B::Potion_Veil_II;case B::Potion_Night:return B::Potion_Night_II;
      default:break;}
    return B::Air;
}
inline bool base(B b){return b==B::Alchemy_Base||drink_variant(b)!=B::Air;}
inline bool reagent(B b){return b==glass||b==B::Rift_Crystal||result(B::Alchemy_Base,b)!=B::Air;}
constexpr float seconds=4.f;
inline bool tick(Block_Entity& e,float dt){
    if(e.type!=Block_Entity_Type::Infusion_Station||e.slots.size()!=3)return false;
    auto& a=e.slots[0];auto& b=e.slots[1];auto& o=e.slots[2];const auto r=result(a.type,b.type);
    if(e.infusion_input!=a.type||e.infusion_reagent!=b.type){e.cook_progress=0;e.infusion_input=a.type;e.infusion_reagent=b.type;}
    if(a.is_empty()||b.is_empty()||r==B::Air||(!o.is_empty()&&(o.type!=r||o.count>=max_stack_for(r)))){e.cook_progress=0;return false;}
    if(!std::isfinite(dt)||dt<=0)return false;
    e.cook_progress+=dt;if(e.cook_progress+1e-5f<seconds)return false;
    e.cook_progress=0;if(o.is_empty())o={r,1};else ++o.count;
    if(--a.count<=0)a={};if(--b.count<=0)b={};return true;
}
}
