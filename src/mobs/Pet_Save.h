#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "mobs/Aquatic_Mob.h"
#include "utils/configs/Config_World.h"
#include <istream>
#include <ostream>
#include <iomanip>
namespace Pet_Save {
inline constexpr const char* magic="OC_PETS_1";
struct Record {Aquatic::Kind kind=Aquatic::Kind::Cat;glm::vec3 position{};float health=0;Pets::State state;std::string effects;std::string custom_name;};
inline void write(std::ostream& out,const Record& r){auto p=r.position;auto s=r.state;out<<unsigned(r.kind)<<' '<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<r.health<<' '<<s.sitting<<' '<<s.love<<' '<<s.cooldown<<' '<<s.baby<<' '<<std::quoted(r.effects);Mob_Name_Tag::write_suffix(out,r.custom_name);out<<'\n';}
inline bool read(std::istream& in,Record& target){Record r;unsigned k,sit;auto& p=r.position;auto& s=r.state;
    if(!(in>>k>>p.x>>p.y>>p.z>>r.health>>sit>>s.love>>s.cooldown>>s.baby))return false;
    if(k>=unsigned(Aquatic::Kind::Count)||!Aquatic::tamable(static_cast<Aquatic::Kind>(k)))return false;
    if(sit>1||s.love>Pets::love_ticks||s.cooldown>Pets::cooldown_ticks||s.baby>Pets::grow_ticks||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(r.health)||r.health<=0||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
    r.kind=static_cast<Aquatic::Kind>(k);r.health=std::min(r.health,Aquatic::get(r.kind).hp);s.tamed=true;s.sitting=sit!=0;in>>std::ws;if(!in.eof()&&(!(in>>std::quoted(r.effects))||!Mob_Name_Tag::read_suffix(in,r.custom_name)))return false;target=std::move(r);return true;
}
}
