#pragma once
#include "entities/animals/Equine_Jump_Profile.h"
#include "entities/animals/Equine_Attribute_Profile.h"
#include "entities/animals/Equine_Coat.h"
#include "mobs/Mob_Name_Tag.h"
#include "mobs/Animal_Lead.h"
#include "world/storage/Inventory_Codec.h"
#include <vector>
#include "entities/animals/Breeding.h"
#include "entities/animals/Horse_Barding.h"
#include "entities/animals/Equine_Kind.h"
#include "utils/configs/Config_World.h"
#include "utils/configs/Config_Mobs.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>

namespace Horse_Save {
inline constexpr size_t pack_slots=15;
inline constexpr size_t max_pack_bytes=pack_slots*(114+World_Transaction::item_codec_detail::max_coffer_bytes);
inline constexpr size_t max_row=4096+max_pack_bytes*2;
struct Record {
    glm::vec3 position{};
    float hp=0,yaw=0;
    Breeding_State breeding;
    Block_Types last=Block_Types::Air,a=Block_Types::Air,b=Block_Types::Air;
    std::string effects,custom_name;
    Block_Types armor=Block_Types::Air;
    bool pending_death=false;
    bool donkey=false;
    std::vector<Item_Stack> cargo;
    bool mule=false;
    bool storm=false;
    Animal_Lead::State leash;uint8_t coat=0,jump_grade=0,attributes=0;
    bool saddle=false;
    Equine::Kind kind() const noexcept {return storm?Equine::Kind::Storm:mule?Equine::Kind::Mule:donkey?Equine::Kind::Donkey:Equine::Kind::Horse;}
};

inline bool armor_state(const Record& r) noexcept {
    if(!Equine_Attribute_Profile::valid(r.attributes)||(r.storm&&r.attributes))return false;
    const float max_hp=Equine_Attribute_Profile::maximum_health(Config::horse_max_health,r.attributes);
    if(r.attributes&&r.hp>max_hp)return false;
    if(!Equine_Jump_Profile::valid(r.jump_grade)||(r.storm&&r.jump_grade))return false;
    if(!Equine_Coat::valid(r.coat)||(r.coat&&r.kind()!=Equine::Kind::Horse))return false;
    if(!Animal_Lead::valid(r.leash)||(r.storm&&r.leash))return false;
    if(r.saddle&&(r.storm||r.breeding.is_baby()))return false;
    if(r.storm)return !r.donkey&&!r.mule&&!r.pending_death&&r.armor==Block_Types::Air&&r.cargo.empty()&&
        r.hp>0.f&&r.hp<=max_hp&&r.breeding.grow_left==0.f&&r.breeding.love_left==0.f&&r.breeding.cooldown_left==0.f&&
        r.last==Block_Types::Air&&r.a==Block_Types::Air&&r.b==Block_Types::Air;
    if(r.mule&&(r.donkey||r.breeding.love_left!=0.f||r.breeding.cooldown_left!=0.f))return false;
    if(Equine::carries_pack(r.kind()))return r.armor==Block_Types::Air&&(r.cargo.empty()||(r.cargo.size()==pack_slots&&!r.breeding.is_baby()))&&
        (r.pending_death?(r.cargo.size()==pack_slots||bool(r.leash)||r.saddle)&&r.hp==0.f:(r.hp>0.f&&r.hp<=max_hp));
    if(!r.cargo.empty())return false;
    if(r.armor==Block_Types::Air)return !r.pending_death||((r.leash||r.saddle)&&r.hp==0.f);
    return Horse_Barding::is(r.armor)&&(r.pending_death?r.hp==0.f:(r.hp>0.f&&r.hp<=max_hp));
}
inline void write(std::ostream& o,const Record& r){
    if(!armor_state(r)){o.setstate(std::ios::failbit);return;}
    std::string payload;
    for(const auto& e:r.cargo)if(!World_Transaction::item_codec_detail::put_stack(payload,e)){
        o.setstate(std::ios::failbit);return;
    }
    if(payload.size()>max_pack_bytes){o.setstate(std::ios::failbit);return;}
    o<<"H "<<std::setprecision(9)<<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.hp<<' '
        <<r.yaw<<' '<<r.breeding.grow_left<<' '<<r.breeding.love_left<<' '<<r.breeding.cooldown_left<<' '
        <<unsigned(r.last)<<' '<<unsigned(r.a)<<' '<<unsigned(r.b)<<' '<<std::quoted(r.effects);
    Mob_Name_Tag::write_suffix(o,r.custom_name);
    if(r.coat)o<<" coat "<<unsigned(r.coat);
    if(r.jump_grade)o<<" jump "<<unsigned(r.jump_grade);
    if(r.attributes)o<<" traits "<<unsigned(r.attributes);
    if(r.saddle)o<<" saddle "<<(r.pending_death?1:0);
    if(r.armor!=Block_Types::Air)o<<" barding "<<unsigned(r.armor)<<' '<<(r.pending_death?1:0);
    if(r.storm)o<<" storm 0";
    if(Equine::carries_pack(r.kind())){
        o<<(r.mule?" mule ":" donkey ")<<(r.pending_death?1:0)<<' '<<r.cargo.size();
        if(!payload.empty()){
            constexpr char hex[]="0123456789abcdef";
            o.put(' ');
            for(unsigned char b:payload){o.put(hex[b>>4]);o.put(hex[b&15]);}
        }
    }
    if(r.leash)o<<" lead "<<unsigned(r.leash.mode)<<' '<<r.leash.paid<<' '<<r.leash.anchor.x<<' '<<r.leash.anchor.y<<' '<<r.leash.anchor.z<<' '<<r.pending_death;
    o<<'\n';
}

// Discard overlong records without allocating more or consuming the next row.
inline bool read_line(std::istream& in,std::string& row,bool& oversized){
    row.clear();oversized=false;
    for(;;){
        const int c=in.get();
        if(c==std::char_traits<char>::eof())return (!row.empty()||oversized)&&!in.bad();
        if(c=='\n')return true;
        if(row.size()==max_row){oversized=true;continue;}
        row.push_back(static_cast<char>(c));
    }
}
inline bool read_row(const std::string& row,const std::locale& locale,Record& dest){
    if(row.size()>max_row||row.find('\0')!=std::string::npos)return false;
    std::istringstream i(row);i.imbue(locale);
    Record r;
    unsigned a,b,c;
    char marker;
    auto& p=r.position;
    auto& g=r.breeding;
    if(!(i>>marker>>p.x>>p.y>>p.z>>r.hp>>r.yaw>>g.grow_left>>g.love_left>>g.cooldown_left>>a>>b>>c)||marker!='H')return false;
    for(float f:{p.x,p.y,p.z,r.hp,r.yaw,g.grow_left,g.love_left,g.cooldown_left})if(!std::isfinite(f))return false;
    if(std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||
        g.grow_left<0||g.grow_left>Config::animal_baby_grow_seconds||g.love_left<0||g.love_left>Config::animal_love_seconds||
        g.cooldown_left<0||g.cooldown_left>Config::animal_breed_cooldown_seconds||a>65535||b>65535||c>65535)return false;
    r.last=Block_Types(a);r.a=Block_Types(b);r.b=Block_Types(c);
    i>>std::ws;
    if(!i.eof()){
        if(!(i>>std::quoted(r.effects))||r.effects.size()>1024)return false;
        i>>std::ws;
        if(!i.eof()&&i.peek()=='"'){
            if(!(i>>std::quoted(r.custom_name))||!Mob_Name_Tag::valid_name(r.custom_name))return false;
            i>>std::ws;
        }
        if(!i.eof()){
            const auto read_lead=[&](bool previous_tag){
                unsigned mode=0,paid=0,dead=0;
                if(!(i>>mode>>paid>>r.leash.anchor.x>>r.leash.anchor.y>>r.leash.anchor.z>>dead)||
                   mode<1||mode>2||paid>1||dead>1||(previous_tag&&r.pending_death!=bool(dead)))return false;
                r.leash.mode=Animal_Lead::Mode(mode);r.leash.paid=bool(paid);r.pending_death=bool(dead);
                return Animal_Lead::valid(r.leash);
            };
            std::string tag,id,state;
            if(!(i>>std::setw(8)>>tag))return false;
            if(tag=="coat"){
                unsigned coat;if(!(i>>coat)||!Equine_Coat::valid(coat)||coat==0)return false;r.coat=uint8_t(coat);
                i>>std::ws;if(i.eof())tag.clear();else if(!(i>>std::setw(8)>>tag))return false;
            }
            if(tag=="jump"){
                unsigned grade;if(!(i>>grade)||!Equine_Jump_Profile::valid(grade)||grade==0)return false;r.jump_grade=uint8_t(grade);
                i>>std::ws;if(i.eof())tag.clear();else if(!(i>>std::setw(8)>>tag))return false;
            }
            if(tag=="traits"){
                unsigned traits;if(!(i>>traits)||!Equine_Attribute_Profile::valid(traits)||traits==0)return false;r.attributes=uint8_t(traits);
                i>>std::ws;if(i.eof())tag.clear();else if(!(i>>std::setw(8)>>tag))return false;
            }
            if(tag=="saddle"){
                unsigned dead;if(!(i>>dead)||dead>1)return false;r.saddle=true;r.pending_death=bool(dead);
                i>>std::ws;if(i.eof())tag.clear();else if(!(i>>std::setw(8)>>tag))return false;
            }
            if(tag.empty()){}
            else if(tag=="lead"){
                if(!read_lead(r.saddle))return false;
            }else if(tag=="barding"){
                if(!(i>>std::setw(5)>>id>>std::setw(3)>>state))return false;
                if(id=="1234")r.armor=Horse_Barding::iron;
                else if(id=="1235")r.armor=Horse_Barding::gilded;
                else if(id=="1236")r.armor=Horse_Barding::diamond;
                else return false;
            }else if(tag=="storm"){
                if(!(i>>std::setw(3)>>state)||state!="0")return false;
                r.storm=true;
            }else if(tag=="donkey"||tag=="mule"){
                if(!(i>>std::setw(3)>>state>>std::setw(4)>>id))return false;
                r.donkey=tag=="donkey";r.mule=tag=="mule";
                if(id=="15"){
                    std::string hex;
                    if(!(i>>std::setw(max_pack_bytes*2+1)>>hex)||hex.empty()||(hex.size()&1)||hex.size()>max_pack_bytes*2)return false;
                    auto nibble=[](char ch){return ch>='0'&&ch<='9'?ch-'0':ch>='a'&&ch<='f'?ch-'a'+10:-1;};
                    std::string bytes;bytes.reserve(hex.size()/2);
                    for(size_t n=0;n<hex.size();n+=2){
                        const int a=nibble(hex[n]),b=nibble(hex[n+1]);
                        if(a<0||b<0)return false;
                        bytes.push_back(char(a*16+b));
                    }
                    World_Transaction::detail::Reader data{bytes};
                    r.cargo.resize(pack_slots);
                    for(auto& slot:r.cargo)if(!World_Transaction::item_codec_detail::get_stack(data,slot))return false;
                    if(!data.remaining.empty())return false;
                }else if(id!="0")return false;
            }else return false;
            if(!tag.empty()&&tag!="lead"){
                if(state!="0"&&state!="1")return false;
                if(r.saddle&&r.pending_death!=(state=="1"))return false;
                r.pending_death=state=="1";
                i>>std::ws;
                if(!i.eof()){
                    std::string next;
                    if(!(i>>std::setw(8)>>next)||next!="lead"||!read_lead(true))return false;
                }
            }
            i>>std::ws;
            if(!i.eof())return false;
        }
    }
    if(!armor_state(r)||(!Equine::carries_pack(r.kind())&&r.armor==Block_Types::Air&&r.hp<=0.f&&!(r.pending_death&&(r.leash||r.saddle))))return false;
    r.hp=std::min(r.hp,Equine_Attribute_Profile::maximum_health(Config::horse_max_health,r.attributes));
    dest=std::move(r);return true;
}
inline bool read(std::istream& in,Record& dest){
    std::string row;bool oversized=false;
    return read_line(in,row,oversized)&&!oversized&&read_row(row,in.getloc(),dest);
}
}
