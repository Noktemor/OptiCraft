#pragma once
#include "core/game/Difficulty_Rules.h"
#include <cstdint>
#include <string_view>
namespace Hardcore_Rules {
enum class State:uint8_t {Normal=0,Alive=1,Dead=2,Observed=3};
// Progression profile is independent of the irreversible life state.
// All three profiles deliberately share the Hard rules until the game
// designer assigns additional mechanics to Plus and PlusPlus.
enum class Tier:uint8_t {Classic=0,Plus=1,PlusPlus=2};
constexpr bool valid_tier(unsigned tier)noexcept{return tier<=unsigned(Tier::PlusPlus);}
constexpr int base_difficulty(Tier tier)noexcept{
    switch(tier){case Tier::Classic:case Tier::Plus:case Tier::PlusPlus:return Difficulty_Rules::hard;}
    return Difficulty_Rules::hard;
}
constexpr const char* tier_locale_key(Tier tier)noexcept{
    switch(tier){case Tier::Plus:return "mode.hardcore_plus";case Tier::PlusPlus:return "mode.hardcore_plus_plus";default:return "mode.hardcore";}
}
constexpr std::string_view tier_name(Tier tier)noexcept{
    switch(tier){case Tier::Plus:return "hardcore+";case Tier::PlusPlus:return "hardcore++";default:return "hardcore";}
}
constexpr const char* debug_name(Tier tier)noexcept{
    switch(tier){case Tier::Plus:return "HARDCORE+";case Tier::PlusPlus:return "HARDCORE++";default:return "HARDCORE";}
}
constexpr bool valid(unsigned state)noexcept{return state<=unsigned(State::Observed);}
constexpr bool enabled(State s)noexcept{return s!=State::Normal;}
constexpr bool dead(State s)noexcept{return s==State::Dead||s==State::Observed;}
constexpr int difficulty(State s,int requested,Tier tier=Tier::Classic)noexcept{return enabled(s)?base_difficulty(tier):Difficulty_Rules::clamp(requested);}
constexpr bool permits_mode(State s,bool survival,bool spectator)noexcept{
    if(s==State::Normal)return true;
    return s==State::Alive?survival&&!spectator:!survival&&spectator;
}
constexpr std::string_view mode(State s)noexcept{return dead(s)?"spectator":"survival";}
constexpr const char* locale_key(State s,Tier tier=Tier::Classic)noexcept{
    if(!dead(s))return tier_locale_key(tier);
    switch(tier){case Tier::Plus:return "mode.hardcore_plus_dead";case Tier::PlusPlus:return "mode.hardcore_plus_plus_dead";default:return "mode.hardcore_dead";}
}
}
