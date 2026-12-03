#pragma once
#include "mobs/Aquatic_Mob.h"
#include "utils/configs/Config_World.h"
#include <istream>
#include <ostream>
#include <iomanip>
#include <sstream>
namespace Carrier_Save {
inline constexpr const char* magic="OC_CARRIERS_1";
struct Record {glm::vec3 position{};float health=0;Block_Entity cargo;std::string effects;};
inline void write(std::ostream& out,glm::vec3 p,float hp,const Block_Entity* cargo,const std::string& effects={}){
    const size_t n=cargo?cargo->slots.size():0;
    out<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<hp<<' '<<n<<' '<<std::quoted(effects)<<'\n';
    if(cargo)for(const auto& st:cargo->slots){out<<unsigned(st.type)<<' '<<st.count<<' '<<st.damage<<' '<<st.enchant_durability<<' '<<st.enchant_efficiency<<' '<<st.enchant_fortune<<' '<<st.enchant_sharpness<<' '<<st.enchant_protection<<' '<<st.enchant_looting<<' '<<st.enchant_feather_falling;
        if(!st.custom_name.empty())out<<' '<<std::quoted(sanitize_item_name(st.custom_name));
        out<<'\n';}
}
inline bool read(std::istream& in,Record& target,unsigned registry_size){
    Record r;auto& p=r.position;auto& hp=r.health;size_t n;
    if(!(in>>p.x>>p.y>>p.z>>hp>>n))return false;
    if(n>81||n%27||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(hp)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||hp<=0)return false;
    std::string rest;std::getline(in,rest);std::istringstream tail(rest);tail>>std::ws;if(!tail.eof()&&!(tail>>std::quoted(r.effects)))return false;
    r.cargo.type=Block_Entity_Type::Chest;r.cargo.slots.resize(n);
    for(auto& st:r.cargo.slots){unsigned id;if(!(in>>id>>st.count>>st.damage>>st.enchant_durability>>st.enchant_efficiency>>st.enchant_fortune>>st.enchant_sharpness>>st.enchant_protection>>st.enchant_looting>>st.enchant_feather_falling))return false;
        if(id>=registry_size||st.count<0||st.count>64||st.damage<0)return false;
        for(int e:{st.enchant_durability,st.enchant_efficiency,st.enchant_fortune,st.enchant_sharpness,st.enchant_protection,st.enchant_looting,st.enchant_feather_falling})if(e<0||e>16)return false;
        st.type=static_cast<Block_Types>(id);
        std::string suffix;std::getline(in,suffix);std::istringstream fields(suffix);fields>>std::ws;
        if(!fields.eof()){std::string name;if(!(fields>>std::quoted(name)))return false;if(!name.empty()&&max_stack_for(st.type)==1)st.custom_name=sanitize_item_name(name);}
    }
    hp=std::min(hp,Aquatic::get(Aquatic::Kind::SlimeJellyfish).hp);target=std::move(r);return true;
}
}
