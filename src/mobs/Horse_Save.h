#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "entities/animals/Breeding.h"
#include "utils/configs/Config_World.h"
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cmath>
#include <iomanip>
#include <istream>
#include <ostream>
namespace Horse_Save {
struct Record {glm::vec3 position{};float hp=0,yaw=0;Breeding_State breeding;Block_Types last=Block_Types::Air,a=Block_Types::Air,b=Block_Types::Air;std::string effects;std::string custom_name;};
inline void write(std::ostream& o,const Record& r){o<<"H "<<std::setprecision(9)<<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.hp<<' '<<r.yaw<<' '<<r.breeding.grow_left<<' '<<r.breeding.love_left<<' '<<r.breeding.cooldown_left<<' '<<unsigned(r.last)<<' '<<unsigned(r.a)<<' '<<unsigned(r.b)<<' '<<std::quoted(r.effects);Mob_Name_Tag::write_suffix(o,r.custom_name);o<<'\n';}
inline bool read(std::istream& i,Record& dest){Record r;unsigned a,b,c;auto& p=r.position;auto& g=r.breeding;char marker;
 if(!(i>>marker>>p.x>>p.y>>p.z>>r.hp>>r.yaw>>g.grow_left>>g.love_left>>g.cooldown_left>>a>>b>>c)||marker!='H')return false;
 for(float f:{p.x,p.y,p.z,r.hp,r.yaw,g.grow_left,g.love_left,g.cooldown_left})if(!std::isfinite(f))return false;
 if(std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||r.hp<=0||g.grow_left<0||g.grow_left>Config::animal_baby_grow_seconds||g.love_left<0||g.love_left>Config::animal_love_seconds||g.cooldown_left<0||g.cooldown_left>Config::animal_breed_cooldown_seconds||a>65535||b>65535||c>65535)return false;
 r.hp=std::min(r.hp,Config::horse_max_health);r.last=Block_Types(a);r.a=Block_Types(b);r.b=Block_Types(c);i>>std::ws;if(!i.eof()&&(!(i>>std::quoted(r.effects))||!Mob_Name_Tag::read_suffix(i,r.custom_name)))return false;dest=std::move(r);return true;
}
}
