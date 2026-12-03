#pragma once
#include "mobs/Aquatic_Mob.h"
#include "utils/configs/Config_World.h"
#include <istream>
#include <ostream>
#include <iomanip>
namespace Pet_Save {
inline constexpr const char* magic="OC_PETS_1";
struct Record {Aquatic::Kind kind=Aquatic::Kind::Cat;glm::vec3 position{};float health=0;Pets::State state;std::string effects;};
inline void write(std::ostream& out,const Record& r){auto p=r.position;auto s=r.state;out<<unsigned(r.kind)<<' '<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<r.health<<' '<<s.sitting<<' '<<s.love<<' '<<s.cooldown<<' '<<s.baby<<' '<<std::quoted(r.effects)<<'\n';}
inline bool read(std::istream& in,Record& target){Record r;unsigned k,sit;auto& p=r.position;auto& s=r.state;
    if(!(in>>k>>p.x>>p.y>>p.z>>r.health>>sit>>s.love>>s.cooldown>>s.baby))return false;
    if(k!=unsigned(Aquatic::Kind::Cat)&&k!=unsigned(Aquatic::Kind::Dog)&&k!=unsigned(Aquatic::Kind::Wolf))return false;
    if(sit>1||s.love>Pets::love_ticks||s.cooldown>Pets::cooldown_ticks||s.baby>Pets::grow_ticks||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(r.health)||r.health<=0||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
    r.kind=static_cast<Aquatic::Kind>(k);r.health=std::min(r.health,Aquatic::get(r.kind).hp);s.tamed=true;s.sitting=sit!=0;if(in.peek()==' '){in>>std::quoted(r.effects);if(!in)return false;}target=r;return true;
}
}
