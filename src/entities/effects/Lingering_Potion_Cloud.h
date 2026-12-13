#pragma once
#include "entities/effects/Status_Effects.h"
#include <glm/vec3.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <istream>
#include <ostream>
#include <limits>
#include <locale>
#include "utils/configs/Config_World.h"
#include <vector>

namespace Lingering_Potion {
// Fixed simulation ticks and milliblocks: no frame-time / FP accumulation drift.
struct Cloud {
    static constexpr unsigned wait_ticks=10, active_ticks=300, period=5, cooldown=20;
    static constexpr int start_radius=3000, min_radius=500, use_loss=500, tick_loss=10;
    glm::vec3 center{};
    Potion_Info effect{};
    uint32_t age=0,player_next_age=0;
    int radius_milli=start_radius;
    struct Visit { uint64_t key; uint32_t next_age; };
    std::vector<Visit> recent;
    float radius()const{return float(radius_milli)*.001f;}
    bool alive()const{return age<wait_ticks+active_ticks&&radius_milli>=min_radius;}
    bool active()const{return alive()&&age>=wait_ticks;}
    bool advance(){
        ++age;
        if(age>=wait_ticks)radius_milli-=tick_loss;
        if(!active()||age%period)return false;
        std::erase_if(recent,[&](const Visit& v){return v.next_age<=age;});
        return true;
    }
    bool apply(glm::vec3 feet,float height,Status_Effects& effects,bool player=false){
        if(!active()||age%period||feet.y>=center.y+.5f||feet.y+height<=center.y)return false;
        const auto delta=feet-center;
        const float r=radius();
        if(delta.x*delta.x+delta.z*delta.z>r*r)return false;
        if(player&&player_next_age>age)return false;
        const uint64_t key=player?0:effects.cloud_target_key();
        if(!player&&std::any_of(recent.begin(),recent.end(),[&](const Visit& v){return v.key==key;}))return false;
        // Reserve before applying the effect, so a failed allocation cannot
        // refresh a target without registering its cooldown and radius cost.
        if(!player&&recent.size()==recent.capacity())recent.reserve(recent.size()*2+4);
        effects.apply(effect.effect,effect.duration,effect.amplifier);
        if(player)player_next_age=age+cooldown;
        else recent.push_back({key,age+cooldown});
        radius_milli-=use_loss;
        return true;
    }
};
inline void save(std::ostream& out,const std::vector<Cloud>& clouds){
    out.imbue(std::locale::classic());
    const auto count=std::count_if(clouds.begin(),clouds.end(),[](const auto& c){return c.alive();});
    out<<"OC_POTION_CLOUDS 1 "<<count<<'\n'<<std::setprecision(std::numeric_limits<float>::max_digits10);
    for(const auto& c:clouds)if(c.alive())
        out<<c.center.x<<' '<<c.center.y<<' '<<c.center.z<<' '<<c.age<<' '<<c.radius_milli<<' '
           <<unsigned(c.effect.effect)<<' '<<c.effect.duration<<' '<<c.effect.amplifier<<' '
           <<c.player_next_age<<'\n';
}
inline bool valid(const Cloud& c){
    const auto p=c.center;
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
        std::abs(p.x)<=3.e7f&&std::abs(p.z)<=3.e7f&&p.y>=Config::world_min_y&&p.y<=Config::world_max_y+1.f&&
        c.alive()&&c.radius_milli<=Cloud::start_radius&&
        unsigned(c.effect.effect)<status_effect_count&&std::isfinite(c.effect.duration)&&
        c.effect.duration>0.f&&c.effect.duration<=3600.f&&c.effect.amplifier>=0&&c.effect.amplifier<=3&&
        c.player_next_age<=c.age+Cloud::cooldown;
}
inline bool load(std::istream& in,std::vector<Cloud>& clouds){
    in.imbue(std::locale::classic());
    std::string magic;unsigned version=0,count=0;
    if(!(in>>std::setw(32)>>magic>>version>>count)||magic!="OC_POTION_CLOUDS"||version!=1||count>1048576)return false;
    std::vector<Cloud> staged;staged.reserve(std::min(size_t(count),size_t(128)));
    for(unsigned i=0;i<count;++i){
        Cloud c;unsigned effect=0;
        if(!(in>>c.center.x>>c.center.y>>c.center.z>>c.age>>c.radius_milli>>
             effect>>c.effect.duration>>c.effect.amplifier>>c.player_next_age)||effect>=status_effect_count)return false;
        c.effect.effect=Status_Effect(effect);
        if(!valid(c))return false;
        staged.push_back(std::move(c));
    }
    in>>std::ws;if(!in.eof()||in.bad())return false;
    clouds.swap(staged);return true;
}
}
