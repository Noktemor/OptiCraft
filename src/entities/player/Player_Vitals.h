#pragma once
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Physics.h"
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
namespace Player_Vitals {
// Exact simulation values; timers count only active simulation, never wall time.
struct State {
    int health=Config::player_max_health,food=Config::player_max_food;
    float saturation=Config::player_initial_saturation,exhaustion=0.f;
    float regen_timer=0.f,heal_fraction=0.f,starvation_timer=0.f;
    float air=Config::breath_max_seconds,drown_timer=0.f;
    bool operator==(const State&)const=default;
};
inline bool valid(const State& s) noexcept{
    const auto bounded=[](float x,float limit){return std::isfinite(x)&&x>=0.f&&x<=limit;};
    return s.health>0&&s.health<=Config::player_max_health&&s.food>=0&&s.food<=Config::player_max_food&&
        bounded(s.saturation,float(s.food))&&bounded(s.exhaustion,10000.f)&&
        bounded(s.regen_timer,Config::hunger_regen_interval)&&bounded(s.heal_fraction,1.f)&&s.heal_fraction<1.f&&
        bounded(s.starvation_timer,Config::starvation_interval)&&
        bounded(s.air,Config::breath_max_seconds)&&bounded(s.drown_timer,Config::drown_damage_interval)&&
        s.drown_timer<Config::drown_damage_interval&&(s.air==0.f||s.drown_timer==0.f);
}
inline std::string encode(const State& s){
    if(!valid(s))return {};
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    out<<"PV2 "<<s.health<<' '<<s.food<<' '<<s.saturation<<' '<<s.exhaustion<<' '<<s.regen_timer<<' '<<s.heal_fraction<<' '<<s.starvation_timer<<' '<<s.air<<' '<<s.drown_timer;
    return out.str();
}
inline std::optional<State> decode(std::string_view text){
    if(text.size()>128)return {};
    std::istringstream in{std::string(text)};in.imbue(std::locale::classic());std::string version,extra;State s;
    if(!(in>>version>>s.health>>s.food>>s.saturation>>s.exhaustion>>s.regen_timer>>s.heal_fraction>>s.starvation_timer))return {};
    if(version=="PV2"){if(!(in>>s.air>>s.drown_timer))return {};}
    else if(version!="PV1")return {};
    if((in>>extra)||!valid(s))return {};
    return s;
}
}
