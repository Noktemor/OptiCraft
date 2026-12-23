#pragma once
#include "mobs/Celestial_Boss_Rules.h"
#include "mobs/Celestial_Death.h"
#include "mobs/Celestial_Progress.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <ostream>
#include <optional>
#include <sstream>
#include <string>

// Постоянное состояние боссов. Визуальные модели и рабочие задания навигации не сериализуются.
namespace Boss_State_Save {
inline constexpr const char* magic = "OC_BOSSES_2";
inline constexpr const char* legacy_magic = "OC_BOSSES_1";
// Финиш и награда — разные состояния. Нулевой count означает, что
// в этой ревизии мира предметы уже принадлежат физическим дропам.
struct Death_Record {
    float elapsed=0.f, finished_at=-1.f, yaw=0.f;
    Celestial_Death::Lunar_Fall lunar;
    unsigned count=0;
    std::array<unsigned,2> items{};
    int xp=0;
};
struct Moon_Shield_Record {
    std::array<float,4> reserves{};
    bool daytime=false;
};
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
    std::optional<Moon_Shield_Record> moon_shields;
    unsigned fight_flags=0;
    std::optional<Death_Record> death;
};
struct Knight_Record {
    std::string name;
    glm::vec3 position{};
    float health=0,yaw=0,state_timer=0,jump_cooldown=0,confidence=0,feint=0;
    int phase=1,state=0,attack=0,pattern=0,followup=0;
    unsigned attack_cooldown=0;
    std::array<float,8> evidence{};
    std::string effects;
    bool sealed_challenge=false;
};
inline bool sane_position(glm::vec3 p) {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
        std::abs(p.x)<1.e7f&&std::abs(p.z)<1.e7f&&p.y>=Config::world_min_y-4&&p.y<=2048;
}
inline bool valid_death(unsigned kind,const Death_Record& d) {
    const auto bounded=[](float n,float lo,float hi) { return std::isfinite(n)&&n>=lo&&n<=hi; };
    if ((kind!=3&&kind!=4)||!bounded(d.elapsed,0.f,1.e7f)||
        (d.finished_at!=-1.f&&!bounded(d.finished_at,0.f,d.elapsed))||
        !bounded(d.yaw,-360.f,360.f)||d.count>d.items.size()||
        (d.xp!=0&&(d.xp<30||d.xp>50))||(!d.count&&d.xp)||
        (!d.count&&d.finished_at<0.f)) return false;
    if (!bounded(d.lunar.downward_speed,0.f,21.f)||
        !bounded(d.lunar.backward_angle,0.f,90.f)||
        !bounded(d.lunar.angular_speed,23.f,155.f)||
        !bounded(d.lunar.settled_visual_y,float(Config::world_min_y)-4.f,2050.f)) return false;
    if (kind==3 && d.finished_at>=0.f && d.lunar.backward_angle!=90.f) return false;
    if (kind==3 && !d.count && d.elapsed-d.finished_at<Celestial_Death::moon_settle_seconds) return false;
    if (kind==4 && (d.count>1 ||
        (d.finished_at>=0.f && d.finished_at<Celestial_Death::solar_charge_seconds))) return false;
    const auto type=[](Block_Types t){return static_cast<unsigned>(t);};
    for (unsigned n=0;n<d.items.size();++n) {
        const auto item=d.items[n];
        if (n>=d.count) { if (item) return false; continue; }
        if (kind==4 ? item!=type(Celestial_Progress::halo)
                    : (item!=type(Celestial_Progress::mantle)&&item!=type(Celestial_Progress::amulet))) return false;
        if (n>0 && item==d.items[n-1]) return false;
    }
    return true;
}
inline bool valid(const Boss_Record& r) {
    if(r.kind>5||r.kind==2||r.name.empty()||r.name.size()>180||r.effects.size()>4096||
        !sane_position(r.position)||!sane_position(r.focus)||!std::isfinite(r.health)||(r.death?r.health!=0.f:r.health<=0.f)||r.health>20000||
        r.phase<0||r.phase>8||r.active_hand<-1||r.active_hand>3||r.sun_move>9||r.sun_previous>9||
        r.phase_ticks>10000000||r.attack_ticks>10000000||r.sun_ticks>10000000||r.sun_sequence>100000000||
        r.combo>64||r.combo_sequence>100000000||r.hit_mask>65535||r.moon_sequence>100000000)return false;
    for(float v:{r.timer,r.attack_timer,r.orbit,r.sun_timeline})if(!std::isfinite(v)||v<0||v>1000000)return false;
    if (r.fight_flags>15u || (r.death&&!valid_death(r.kind,*r.death))) return false;
    if (r.moon_shields) {
        if (r.kind != 3) return false;
        for (float hp : r.moon_shields->reserves)
            if (!std::isfinite(hp) || hp < 0.f || hp > Celestial_Boss_Rules::MoonShieldHealth) return false;
    }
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
    out << ' ' << std::quoted(r.effects);
    if (r.moon_shields) {
        out << " M " << static_cast<int>(r.moon_shields->daytime);
        for (float hp : r.moon_shields->reserves) out << ' ' << hp;
    }
    if (r.fight_flags) out<<" F "<<r.fight_flags;
    if (r.death) {
        const auto& d=*r.death;
        out<<" D "<<d.elapsed<<' '<<d.finished_at<<' '<<d.yaw
           <<' '<<d.lunar.downward_speed<<' '<<d.lunar.backward_angle
           <<' '<<d.lunar.angular_speed<<' '<<d.lunar.settled_visual_y
           <<' '<<d.count<<' '<<d.items[0]<<' '<<d.items[1]<<' '<<d.xp;
    }
    out << '\n';
}
inline bool read(std::istream& in,Boss_Record& dest){
    Boss_Record r;char tag=0;
    if(!(in>>tag>>r.kind>>std::quoted(r.name)>>r.position.x>>r.position.y>>r.position.z>>r.health>>r.phase>>r.phase_ticks
         >>r.timer>>r.attack_timer>>r.attack_ticks>>r.orbit>>r.combo>>r.combo_sequence>>r.hit_mask>>r.moon_sequence
         >>r.sun_move>>r.sun_previous>>r.sun_ticks>>r.sun_sequence>>r.sun_timeline>>r.active_hand
         >>r.focus.x>>r.focus.y>>r.focus.z)||tag!='B')return false;
    for(auto& h:r.parts)if(!(in>>h))return false;
    if(!(in>>std::quoted(r.effects)))return false;
    // Старые записи заканчиваются строкой эффектов; запасные щиты есть только в новых.
    in >> std::ws;
    bool parsed_flags=false;
    for (int extensions=0;extensions<3&&!in.eof();++extensions) {
        char extension=0;
        if (!(in>>extension)) return false;
        if (extension=='M'&&!r.moon_shields) {
            int daytime=0;
            Moon_Shield_Record moon;
            if (!(in>>daytime)||(daytime!=0&&daytime!=1)) return false;
            moon.daytime=daytime==1;
            for (float& hp:moon.reserves) if (!(in>>hp)) return false;
            r.moon_shields=moon;
        } else if (extension=='F'&&!parsed_flags) {
            if (!(in>>r.fight_flags)) return false;
            parsed_flags=true;
        } else if (extension=='D'&&!r.death) {
            Death_Record d;
            if (!(in>>d.elapsed>>d.finished_at>>d.yaw>>d.lunar.downward_speed
                    >>d.lunar.backward_angle>>d.lunar.angular_speed>>d.lunar.settled_visual_y
                    >>d.count>>d.items[0]>>d.items[1]>>d.xp)) return false;
            r.death=d;
        } else return false;
        in>>std::ws;
    }
    if (!in.eof() || !valid(r)) return false;
    dest=std::move(r);return true;
}
inline void write(std::ostream& out,const Knight_Record& r) {
    out<<'K'<<' '<<std::quoted(r.name)<<' '<<std::setprecision(9)
       <<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.health<<' '<<r.yaw
       <<' '<<r.phase<<' '<<r.state<<' '<<r.attack<<' '<<r.state_timer<<' '<<r.attack_cooldown
       <<' '<<r.jump_cooldown<<' '<<r.pattern<<' '<<r.confidence<<' '<<r.feint<<' '<<r.followup;
    for(float e:r.evidence)out<<' '<<e;
    out<<' '<<std::quoted(r.effects);
    // Ordinary and pre-137 Knights retain their original byte encoding.
    if(r.sealed_challenge)out<<" S";
    out<<'\n';
}
inline bool read(std::istream& in,Knight_Record& dest) {
    Knight_Record r;char tag=0;
    if(!(in>>tag>>std::quoted(r.name)>>r.position.x>>r.position.y>>r.position.z>>r.health>>r.yaw
         >>r.phase>>r.state>>r.attack>>r.state_timer>>r.attack_cooldown>>r.jump_cooldown>>r.pattern
         >>r.confidence>>r.feint>>r.followup)||tag!='K')return false;
    for(auto& e:r.evidence)if(!(in>>e))return false;
    if(!(in>>std::quoted(r.effects)))return false;
    const auto separator=in.peek();
    if(separator!=std::char_traits<char>::eof()&&separator!=' '&&separator!='\t'&&separator!='\r'&&separator!='\n')
        return false;
    in>>std::ws;
    if(!in.eof()){
        char origin=0;
        if(!(in>>origin)||origin!='S')return false;
        r.sealed_challenge=true;
        in>>std::ws;
    }
    if(in.bad()||!in.eof()||!valid(r))return false;
    dest=std::move(r);return true;
}
}
