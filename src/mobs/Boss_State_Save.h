#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>

// Постоянное состояние боссов. Визуальные модели и рабочие задания навигации не сериализуются.
namespace Boss_State_Save {
inline constexpr const char* magic = "OC_BOSSES_1";
struct Boss_Record {
    unsigned kind=0;
    std::string name;
    glm::vec3 position{},focus{};
    float health=0,timer=0,attack_timer=0,orbit=0,sun_timeline=0;
    int phase=0,active_hand=-1;
    unsigned phase_ticks=0,attack_ticks=0,combo=0,combo_sequence=0,hit_mask=0,moon_sequence=0;
    unsigned sun_move=0,sun_previous=0,sun_ticks=0,sun_sequence=0;
    std::array<float,4> parts{};
    std::string effects;
};
struct Knight_Record {
    std::string name;
    glm::vec3 position{};
    float health=0,yaw=0,state_timer=0,jump_cooldown=0,confidence=0,feint=0;
    int phase=1,state=0,attack=0,pattern=0,followup=0;
    unsigned attack_cooldown=0;
    std::array<float,8> evidence{};
    std::string effects;
};
inline bool sane_position(glm::vec3 p) {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
        std::abs(p.x)<1.e7f&&std::abs(p.z)<1.e7f&&p.y>=-128&&p.y<=2048;
}
inline bool valid(const Boss_Record& r) {
    if(r.kind>4||r.kind==2||r.name.empty()||r.name.size()>180||r.effects.size()>4096||
        !sane_position(r.position)||!sane_position(r.focus)||!std::isfinite(r.health)||r.health<=0||r.health>20000||
        r.phase<0||r.phase>8||r.active_hand<-1||r.active_hand>3||r.sun_move>9||r.sun_previous>9||
        r.phase_ticks>10000000||r.attack_ticks>10000000||r.sun_ticks>10000000||r.sun_sequence>100000000||
        r.combo>64||r.combo_sequence>100000000||r.hit_mask>65535||r.moon_sequence>100000000)return false;
    for(float v:{r.timer,r.attack_timer,r.orbit,r.sun_timeline})if(!std::isfinite(v)||v<0||v>1000000)return false;
    for(float v:r.parts)if(!std::isfinite(v)||v<0||v>10000)return false;
    return true;
}
inline bool valid(const Knight_Record& r) {
    if(r.name.empty()||r.name.size()>180||r.effects.size()>4096||!sane_position(r.position)||
        !std::isfinite(r.health)||r.health<=0||r.health>1200||r.phase<1||r.phase>5||
        r.state<0||r.state>7||r.attack<0||r.attack>8||r.pattern<0||r.pattern>7||
        r.followup<0||r.followup>8||r.attack_cooldown>10000000)return false;
    for(float v:{r.yaw,r.state_timer,r.jump_cooldown,r.confidence,r.feint})if(!std::isfinite(v)||std::abs(v)>100000)return false;
    if(r.confidence<0||r.confidence>1.f)return false;
    for(float v:r.evidence)if(!std::isfinite(v)||v<0||v>100000)return false;
    return true;
}
inline void write(std::ostream& out,const Boss_Record& r) {
    out<<'B'<<' '<<r.kind<<' '<<std::quoted(r.name)<<' '<<std::setprecision(9)
       <<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.health<<' '<<r.phase<<' '<<r.phase_ticks
       <<' '<<r.timer<<' '<<r.attack_timer<<' '<<r.attack_ticks<<' '<<r.orbit<<' '<<r.combo<<' '<<r.combo_sequence
       <<' '<<r.hit_mask<<' '<<r.moon_sequence<<' '<<r.sun_move<<' '<<r.sun_previous<<' '<<r.sun_ticks
       <<' '<<r.sun_sequence<<' '<<r.sun_timeline<<' '<<r.active_hand<<' '<<r.focus.x<<' '<<r.focus.y<<' '<<r.focus.z;
    for(float h:r.parts)out<<' '<<h;
    out<<' '<<std::quoted(r.effects)<<'\n';
}
inline bool read(std::istream& in,Boss_Record& dest){
    Boss_Record r;char tag=0;
    if(!(in>>tag>>r.kind>>std::quoted(r.name)>>r.position.x>>r.position.y>>r.position.z>>r.health>>r.phase>>r.phase_ticks
         >>r.timer>>r.attack_timer>>r.attack_ticks>>r.orbit>>r.combo>>r.combo_sequence>>r.hit_mask>>r.moon_sequence
         >>r.sun_move>>r.sun_previous>>r.sun_ticks>>r.sun_sequence>>r.sun_timeline>>r.active_hand
         >>r.focus.x>>r.focus.y>>r.focus.z)||tag!='B')return false;
    for(auto& h:r.parts)if(!(in>>h))return false;
    if(!(in>>std::quoted(r.effects)))return false;
    in>>std::ws;if(!in.eof()||!valid(r))return false;
    dest=std::move(r);return true;
}
inline void write(std::ostream& out,const Knight_Record& r) {
    out<<'K'<<' '<<std::quoted(r.name)<<' '<<std::setprecision(9)
       <<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.health<<' '<<r.yaw
       <<' '<<r.phase<<' '<<r.state<<' '<<r.attack<<' '<<r.state_timer<<' '<<r.attack_cooldown
       <<' '<<r.jump_cooldown<<' '<<r.pattern<<' '<<r.confidence<<' '<<r.feint<<' '<<r.followup;
    for(float e:r.evidence)out<<' '<<e;
    out<<' '<<std::quoted(r.effects)<<'\n';
}
inline bool read(std::istream& in,Knight_Record& dest) {
    Knight_Record r;char tag=0;
    if(!(in>>tag>>std::quoted(r.name)>>r.position.x>>r.position.y>>r.position.z>>r.health>>r.yaw
         >>r.phase>>r.state>>r.attack>>r.state_timer>>r.attack_cooldown>>r.jump_cooldown>>r.pattern
         >>r.confidence>>r.feint>>r.followup)||tag!='K')return false;
    for(auto& e:r.evidence)if(!(in>>e))return false;
    if(!(in>>std::quoted(r.effects)))return false;
    in>>std::ws;if(!in.eof()||!valid(r))return false;
    dest=std::move(r);return true;
}
}
