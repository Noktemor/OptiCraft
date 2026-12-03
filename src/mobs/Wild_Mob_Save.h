#pragma once
#include "entities/animals/Breeding.h"
#include "mobs/Mob_Equipment.h"
#include "mobs/Pet_Rules.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Sleeping records have no model, physics agent, or AI. Time is frozen while asleep.
namespace Wild_Mob_Save {
inline constexpr const char* magic="OC_WILD_3";
inline constexpr const char* old_magic="OC_WILD_2";
inline constexpr const char* older_magic="OC_WILD_1";
enum class Group : unsigned { Pig, Passive, Horse, Hostile, Fauna };
inline constexpr unsigned hostile_kind_count=13; // stable hostile enum IDs 0..12
struct Record {
    Group group=Group::Pig;
    unsigned kind=0,tier=0;
    glm::vec3 position{};
    float hp=0,yaw=0;
    Breeding_State breeding{};
    Pets::State pet{};
    bool trusted=false;
    bool wool=true;
    float wool_timer=0,egg_timer=360;
    unsigned last_food=0,parent_a=0,parent_b=0;
    std::array<unsigned, static_cast<std::size_t>(Mob_Equipment_Slot::Count)> equip{};
    std::string effects;
};
inline bool valid(const Record& r) {
    const auto p=r.position;
    for(float v:{p.x,p.y,p.z,r.hp,r.yaw,r.breeding.grow_left,r.breeding.love_left,r.breeding.cooldown_left,r.wool_timer,r.egg_timer})if(!std::isfinite(v))return false;
    if(std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||r.hp<=0||r.hp>10000||r.effects.size()>4096)return false;
    if(r.breeding.grow_left<0||r.breeding.grow_left>Config::animal_baby_grow_seconds||r.breeding.love_left<0||r.breeding.love_left>Config::animal_love_seconds||r.breeding.cooldown_left<0||r.breeding.cooldown_left>Config::animal_breed_cooldown_seconds)return false;
    if(r.pet.tamed||r.pet.sitting||r.pet.love>Pets::love_ticks||r.pet.cooldown>Pets::cooldown_ticks||r.pet.baby>Pets::grow_ticks||r.wool_timer<0||r.wool_timer>86400||r.egg_timer<0||r.egg_timer>86400||r.last_food>65535||r.parent_a>65535||r.parent_b>65535)return false;
    if(r.trusted&&(r.group!=Group::Fauna||r.kind!=12))return false;
    for(const auto id:r.equip) if(id>=k_max_block_types) return false;
    switch(r.group){case Group::Pig:case Group::Horse:return r.kind==0;case Group::Passive:return r.kind<3;case Group::Hostile:return r.kind<hostile_kind_count&&r.tier<=2;case Group::Fauna:return r.kind<13;default:return false;}
}
inline void write(std::ostream& o,const Record& r){
    o<<unsigned(r.group)<<' '<<r.kind<<' '<<r.tier<<' '<<std::setprecision(9)<<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.hp<<' '<<r.yaw<<' '<<r.breeding.grow_left<<' '<<r.breeding.love_left<<' '<<r.breeding.cooldown_left<<' '<<r.pet.love<<' '<<r.pet.cooldown<<' '<<r.pet.baby<<' '<<r.wool<<' '<<r.wool_timer<<' '<<r.egg_timer<<' '<<r.last_food<<' '<<r.parent_a<<' '<<r.parent_b<<' '<<std::quoted(r.effects)<<' '<<r.trusted;
    for(const auto id:r.equip) o<<' '<<id;
    o<<'\n';
}
inline bool read(std::istream& in,Record& dest,int format_version=3){Record r;unsigned g,w;
    if(!(in>>g>>r.kind>>r.tier>>r.position.x>>r.position.y>>r.position.z>>r.hp>>r.yaw>>r.breeding.grow_left>>r.breeding.love_left>>r.breeding.cooldown_left>>r.pet.love>>r.pet.cooldown>>r.pet.baby>>w>>r.wool_timer>>r.egg_timer>>r.last_food>>r.parent_a>>r.parent_b>>std::quoted(r.effects))||g>unsigned(Group::Fauna)||w>1)return false;
    r.group=Group(g);r.wool=w!=0;
    if(format_version>=2){unsigned trusted=0;if(!(in>>trusted)||trusted>1)return false;r.trusted=trusted!=0;}
    if(format_version>=3) for(auto& id:r.equip) if(!(in>>id)) return false;
    in>>std::ws;if(!in.eof()||!valid(r))return false;dest=std::move(r);return true;
}
using Key=std::pair<int,int>;
inline constexpr int region_size=64;
inline Key key(glm::vec3 p){return {int(std::floor(p.x/region_size)),int(std::floor(p.z/region_size))};}
class Store {
    std::map<Key,std::deque<Record>> m_regions;
    size_t m_cursor=0;
public:
    void clear(){m_regions.clear();m_cursor=0;}
    void add(Record r){if(valid(r))m_regions[key(r.position)].push_back(std::move(r));}
    size_t count() const {size_t n=0;for(const auto& [k,q]:m_regions)n+=q.size();return n;}
    template<class Fn> void each(Fn&& f)const{for(const auto& [k,q]:m_regions)for(const auto& r:q)f(r);}
    template<class Pred> void remove_if(Pred&& f){for(auto i=m_regions.begin();i!=m_regions.end();){std::erase_if(i->second,f);if(i->second.empty())i=m_regions.erase(i);else ++i;}}
    // Only probe nearby region keys; failed candidates rotate so one blocked mob cannot starve others.
    template<class Fn> unsigned wake(glm::vec3 center,float radius,unsigned budget,Fn&& f){
        auto lo=key(center-glm::vec3(radius,0,radius)),hi=key(center+glm::vec3(radius,0,radius));
        const size_t width=size_t(hi.first-lo.first+1),height=size_t(hi.second-lo.second+1),total=width*height;
        if(!total||!budget)return 0;
        unsigned attempted=0;size_t visited=0;
        const size_t start=m_cursor%total;
        for(;visited<total&&attempted<budget;++visited){const size_t slot=(start+visited)%total;auto i=m_regions.find({lo.first+int(slot%width),lo.second+int(slot/width)});if(i==m_regions.end())continue;
            auto& q=i->second;const auto n=std::min<size_t>(q.size(),std::min<unsigned>(4,budget-attempted));
            for(size_t j=0;j<n;++j){Record r=std::move(q.front());q.pop_front();++attempted;if(!f(r))q.push_back(std::move(r));}
            if(q.empty())m_regions.erase(i);
        }
        m_cursor=(start+std::max<size_t>(1,visited))%total;return attempted;
    }
    void save(std::ostream& out)const{each([&](const Record& r){write(out,r);});}
    void load(std::istream& in){std::string line;if(!std::getline(in,line)||(line!=magic&&line!=old_magic&&line!=older_magic))return;
        const int format_version=line==magic?3:(line==old_magic?2:1);clear();while(std::getline(in,line)){if(line.size()>8192)continue;std::istringstream row(line);Record r;if(read(row,r,format_version))add(std::move(r));}}
};
}
