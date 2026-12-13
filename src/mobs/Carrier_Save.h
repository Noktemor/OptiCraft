#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "world/storage/Coffer_Payload.h"
#include "mobs/Aquatic_Mob.h"
#include "utils/configs/Config_World.h"
#include <istream>
#include <ostream>
#include <iomanip>
#include <sstream>
namespace Carrier_Save {
inline constexpr const char* magic="OC_CARRIERS_2";
inline constexpr const char* legacy_magic="OC_CARRIERS_1";
struct Record {glm::vec3 position{};float health=0;Block_Entity cargo;std::string effects;std::string custom_name;};
inline void write(std::ostream& out,glm::vec3 p,float hp,const Block_Entity* cargo,const std::string& effects={},const std::string& name={}){
    const size_t n=cargo?cargo->slots.size():0;
    out<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<hp<<' '<<n<<' '<<std::quoted(effects);Mob_Name_Tag::write_suffix(out,name);out<<'\n';
    if(cargo)for(const auto& st:cargo->slots){out<<unsigned(st.type)<<' '<<st.count<<' '<<st.damage<<' '<<st.enchant_durability<<' '<<st.enchant_efficiency<<' '<<st.enchant_fortune<<' '<<st.enchant_sharpness<<' '<<st.enchant_protection<<' '<<st.enchant_looting<<' '<<st.enchant_feather_falling;
        if(!st.custom_name.empty()||st.coffer||st.survey_id)out<<' '<<std::quoted(sanitize_item_name(st.custom_name));
        if(st.coffer){out<<' ';Coffer_Payload::write_hex(out,st);}
        if(st.survey_id)out<<' '<<st.survey_id;
        out<<'\n';}
}
inline bool read(std::istream& in,Record& target,unsigned registry_size,bool allow_pending=false){
    Record r;auto& p=r.position;auto& hp=r.health;size_t n;
    if(!(in>>p.x>>p.y>>p.z>>hp>>n))return false;
    if(n>81||n%27||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(hp)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||hp<0||(hp==0&&(!allow_pending||n==0)))return false;
    std::string rest;std::getline(in,rest);std::istringstream tail(rest);tail>>std::ws;if(!tail.eof()&&(!(tail>>std::quoted(r.effects))||!Mob_Name_Tag::read_suffix(tail,r.custom_name)))return false;
    r.cargo.type=Block_Entity_Type::Chest;r.cargo.slots.resize(n);
    for(auto& st:r.cargo.slots){unsigned id;if(!(in>>id>>st.count>>st.damage>>st.enchant_durability>>st.enchant_efficiency>>st.enchant_fortune>>st.enchant_sharpness>>st.enchant_protection>>st.enchant_looting>>st.enchant_feather_falling))return false;
        if(id>=registry_size||st.count<0||st.count>64||st.damage<0)return false;
        for(int e:{st.enchant_durability,st.enchant_efficiency,st.enchant_fortune,st.enchant_sharpness,st.enchant_protection,st.enchant_looting,st.enchant_feather_falling})if(e<0||e>16)return false;
        st.type=static_cast<Block_Types>(id);
        std::string suffix;std::getline(in,suffix);std::istringstream fields(suffix);fields>>std::ws;
        if(!fields.eof()){std::string name;if(!(fields>>std::quoted(name)))return false;if(!name.empty()&&max_stack_for(st.type)==1)st.custom_name=sanitize_item_name(name);
            fields>>std::ws;
            if(st.type==k_filled_survey_map){if(!(fields>>st.survey_id))return false;}
            else if(!fields.eof()&&!Coffer_Payload::read_token(fields,st))return false;
            fields>>std::ws;if(!fields.eof())return false;
        }
        if(!valid_survey_ref(st))return false;
    }
    hp=std::min(hp,Aquatic::get(Aquatic::Kind::SlimeJellyfish).hp);target=std::move(r);return true;
}
}
