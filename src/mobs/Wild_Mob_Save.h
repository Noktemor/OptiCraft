#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "mobs/Animal_Lead.h"
#include "entities/animals/Breeding.h"
#include "mobs/Mob_Equipment.h"
#include "world/storage/Inventory_Codec.h"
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
#include <stdexcept>
#include <string>
#include <vector>

// Sleeping records have no model, physics agent, or AI. Time is frozen while asleep.
namespace Wild_Mob_Save {
inline constexpr const char* magic="OC_WILD_8";
inline constexpr const char* v7_magic="OC_WILD_7";
inline constexpr const char* v6_magic="OC_WILD_6";
inline constexpr const char* v5_magic="OC_WILD_5";
inline constexpr const char* v4_magic="OC_WILD_4";
inline constexpr const char* previous_magic="OC_WILD_3";
inline constexpr const char* old_magic="OC_WILD_2";
inline constexpr const char* older_magic="OC_WILD_1";
enum class Group : unsigned { Pig, Passive, Horse, Hostile, Fauna, PendingSplit };
inline constexpr unsigned slime_kind_id=6; // stable Hostile_Kind::Slime ID
inline constexpr unsigned hostile_kind_count=13; // stable hostile enum IDs 0..12
inline constexpr unsigned fauna_kind_count=14; // stable fauna enum IDs, appended rather than renumbered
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
    uint8_t recoverable_armor=0;
    std::string equipment_extra; // Present only when armor has non-default item state.
    std::string effects;
    std::string custom_name;
    Animal_Lead::State leash;
};
inline constexpr std::size_t armor_begin=std::size_t(Mob_Equipment_Slot::Helmet);
inline constexpr std::size_t equip_count=std::size_t(Mob_Equipment_Slot::Count);
inline constexpr std::size_t extra_limit=4*(16+96);
inline void capture_equipment(Record& r,const Mob_Equipment& gear) {
    std::string extra;
    bool special=false;
    for(std::size_t i=0;i<r.equip.size();++i){
        const auto& item=gear.slots[i];
        r.equip[i]=item.is_empty()?0:unsigned(item.type);
        if(i>=armor_begin&&!item.is_empty())
            special|=item.damage!=0||!item.custom_name.empty()||
                World_Transaction::item_codec_detail::enchantments(item)!=std::array<int,7>{};
    }
    if(special)for(std::size_t i=armor_begin;i<r.equip.size();++i)
        if(!World_Transaction::item_codec_detail::put_stack(extra,gear.slots[i]))
            throw std::runtime_error("Invalid mob armor");
    r.equipment_extra=std::move(extra);
    r.recoverable_armor=gear.recoverable_armor;
}
inline bool decode_extra(const Record& r,std::array<Item_Stack,equip_count-armor_begin>& items) {
    if(r.group!=Group::Hostile||r.equipment_extra.empty()||r.equipment_extra.size()>extra_limit)return false;
    World_Transaction::detail::Reader reader{r.equipment_extra};
    for(std::size_t j=0;j<items.size();++j){
        auto& item=items[j];
        if(!World_Transaction::item_codec_detail::get_stack(reader,item,false)||unsigned(item.type)!=r.equip[armor_begin+j])return false;
        if(!item.is_empty()&&(item.count!=1||item.survey_id||
              get_block_props(item.type).armor_slot!=Armor_Slot(j+1)))return false;
    }
    return reader.remaining.empty();
}
inline bool restore_equipment(const Record& r,Mob_Equipment& gear) {
    Mob_Equipment loaded{};
    std::array<Item_Stack,equip_count-armor_begin> items;
    if(!r.equipment_extra.empty()&&!decode_extra(r,items))return false;
    for(std::size_t i=0;i<r.equip.size();++i)if(r.equip[i])
        loaded.slots[i]=i>=armor_begin&&!r.equipment_extra.empty()
            ?std::move(items[i-armor_begin]):Item_Stack{Block_Types(r.equip[i]),1};
    loaded.recoverable_armor=r.recoverable_armor;
    gear=std::move(loaded);
    return true;
}
inline bool valid_equipment(const Record& r) {
    for(std::size_t i=armor_begin;i<equip_count;++i)if(r.recoverable_armor&(1u<<(i-armor_begin))){
        const auto id=static_cast<Block_ID>(r.equip[i]);
        const auto& registry=Block_Registry::get_instance();
        if(r.equip[i]>=k_max_block_types||!registry.is_known(id)||registry.is_reserved(id)||
           registry.get_properties(id).armor_slot!=Armor_Slot(i-armor_begin+1))return false;
    }
    if(r.equipment_extra.empty())return true;
    std::array<Item_Stack,equip_count-armor_begin> items;
    return decode_extra(r,items);
}
inline bool valid(const Record& r) {
    if(!Animal_Lead::valid(r.leash)||(r.leash&&r.group!=Group::Pig&&r.group!=Group::Passive))return false;
    const auto p=r.position;
    for(float v:{p.x,p.y,p.z,r.hp,r.yaw,r.breeding.grow_left,r.breeding.love_left,r.breeding.cooldown_left,r.wool_timer,r.egg_timer})if(!std::isfinite(v))return false;
    if(std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||(r.group==Group::PendingSplit?r.hp!=0:r.hp<=0)||r.hp>10000||r.effects.size()>4096||!Mob_Name_Tag::valid_name(r.custom_name)||(r.group==Group::PendingSplit&&!r.custom_name.empty()))return false;
    if(r.breeding.grow_left<0||r.breeding.grow_left>Config::animal_baby_grow_seconds||r.breeding.love_left<0||r.breeding.love_left>Config::animal_love_seconds||r.breeding.cooldown_left<0||r.breeding.cooldown_left>Config::animal_breed_cooldown_seconds)return false;
    if(r.pet.tamed||r.pet.sitting||r.pet.love>Pets::love_ticks||r.pet.cooldown>Pets::cooldown_ticks||r.pet.baby>Pets::grow_ticks||r.wool_timer<0||r.wool_timer>86400||r.egg_timer<0||r.egg_timer>86400||r.last_food>65535||r.parent_a>65535||r.parent_b>65535)return false;
    if(r.trusted&&(r.group!=Group::Fauna||r.kind!=12))return false;
    for(const auto id:r.equip) if(id>=k_max_block_types) return false;
    if(r.recoverable_armor){
        if(r.group!=Group::Hostile||r.kind>1||r.recoverable_armor>15)return false;
        for(std::size_t i=armor_begin;i<equip_count;++i)
            if((r.recoverable_armor&(1u<<(i-armor_begin)))&&r.equip[i]==0)return false;
    }
    if(r.equipment_extra.size()>extra_limit||(!r.equipment_extra.empty()&&r.group!=Group::Hostile))return false;
    switch(r.group){case Group::Pig:case Group::Horse:return r.kind==0;case Group::Passive:return r.kind<3;case Group::Hostile:return r.kind<hostile_kind_count&&r.tier<=2;case Group::Fauna:return r.kind<fauna_kind_count;case Group::PendingSplit:return r.kind==slime_kind_id&&r.tier>=1&&r.tier<=2;default:return false;}
}
inline Record pending_split(glm::vec3 position,unsigned tier){
    Record r;r.group=Group::PendingSplit;r.kind=slime_kind_id;r.tier=tier;r.position=position;return r;
}
inline bool hostile_record(const Record& r){return r.group==Group::Hostile||r.group==Group::PendingSplit;}
inline void write(std::ostream& o,const Record& r){
    o<<unsigned(r.group)<<' '<<r.kind<<' '<<r.tier<<' '<<std::setprecision(9)<<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.hp<<' '<<r.yaw<<' '<<r.breeding.grow_left<<' '<<r.breeding.love_left<<' '<<r.breeding.cooldown_left<<' '<<r.pet.love<<' '<<r.pet.cooldown<<' '<<r.pet.baby<<' '<<r.wool<<' '<<r.wool_timer<<' '<<r.egg_timer<<' '<<r.last_food<<' '<<r.parent_a<<' '<<r.parent_b<<' '<<std::quoted(r.effects)<<' '<<r.trusted;
    for(const auto id:r.equip) o<<' '<<id;
    o<<' '<<unsigned(r.leash.mode)<<' '<<r.leash.paid<<' '<<r.leash.anchor.x<<' '<<r.leash.anchor.y<<' '<<r.leash.anchor.z;
    o<<' '<<unsigned(r.recoverable_armor)<<' ';
    if(r.equipment_extra.empty())o<<'-';
    else {
        constexpr char hex[]="0123456789abcdef";
        for(unsigned char c:r.equipment_extra)o<<hex[c>>4]<<hex[c&15];
    }
    Mob_Name_Tag::write_suffix(o,r.custom_name);o<<'\n';
}
inline bool read(std::istream& in,Record& dest,int format_version=8){Record r;unsigned g,w;
    if(!(in>>g>>r.kind>>r.tier>>r.position.x>>r.position.y>>r.position.z>>r.hp>>r.yaw>>r.breeding.grow_left>>r.breeding.love_left>>r.breeding.cooldown_left>>r.pet.love>>r.pet.cooldown>>r.pet.baby>>w>>r.wool_timer>>r.egg_timer>>r.last_food>>r.parent_a>>r.parent_b>>std::quoted(r.effects))||g>unsigned(format_version>=4?Group::PendingSplit:Group::Fauna)||w>1)return false;
    r.group=Group(g);r.wool=w!=0;
    if(format_version>=2){unsigned trusted=0;if(!(in>>trusted)||trusted>1)return false;r.trusted=trusted!=0;}
    if(format_version>=3) for(auto& id:r.equip) if(!(in>>id)) return false;
    if(format_version>=6){
        unsigned mode=0,paid=0;
        if(!(in>>mode>>paid>>r.leash.anchor.x>>r.leash.anchor.y>>r.leash.anchor.z)||
           mode>unsigned(Animal_Lead::Mode::Fence)||paid>1)return false;
        r.leash.mode=Animal_Lead::Mode(mode);r.leash.paid=paid!=0;
    }
    if(format_version>=8){
        unsigned mask;
        if(!(in>>mask)||mask>15)return false;
        r.recoverable_armor=uint8_t(mask);
    }
    if(format_version>=7){
        std::string extra;if(!(in>>extra))return false;
        if(extra!="-"){
            if(extra.empty()||extra.size()%2||extra.size()>2*extra_limit)return false;
            const auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
            for(std::size_t i=0;i<extra.size();i+=2){
                const int hi=nibble(extra[i]),lo=nibble(extra[i+1]);
                if(hi<0||lo<0)return false;
                r.equipment_extra.push_back(char((hi<<4)|lo));
            }
        }
    }
    if(format_version>=5){ if(!Mob_Name_Tag::read_suffix(in,r.custom_name))return false; }
    else { in>>std::ws;if(!in.eof())return false; }
    if(!valid(r))return false;dest=std::move(r);return true;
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
            for(size_t j=0;j<n;++j){++attempted;
                // Keep ownership until the callback commits. If the callback or
                // deque growth throws, the original front record is retained.
                if(f(q.front()))q.pop_front();
                else {q.push_back(std::move(q.front()));q.pop_front();}}
            if(q.empty())m_regions.erase(i);
        }
        m_cursor=(start+std::max<size_t>(1,visited))%total;return attempted;
    }
    void save(std::ostream& out)const{each([&](const Record& r){write(out,r);});}
    void load(std::istream& in,bool (*admit)(const Record&)=nullptr){std::string line;if(!std::getline(in,line)||(line!=magic&&line!=v7_magic&&line!=v6_magic&&line!=v5_magic&&line!=v4_magic&&line!=previous_magic&&line!=old_magic&&line!=older_magic))return;
        const int format_version=line==magic?8:(line==v7_magic?7:(line==v6_magic?6:(line==v5_magic?5:(line==v4_magic?4:(line==previous_magic?3:(line==old_magic?2:1))))));clear();while(std::getline(in,line)){if(line.size()>8192)continue;std::istringstream row(line);Record r;if(read(row,r,format_version)&&(!admit||admit(r)))add(std::move(r));}}
};
}
