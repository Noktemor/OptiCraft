#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "mobs/Aquatic_Mob.h"
#include "utils/configs/Config_World.h"
#include <istream>
#include <ostream>
#include <iomanip>
#include "world/storage/Inventory_Codec.h"
#include "world/blocks/Wool_Carpet.h"
namespace Pet_Save {
inline constexpr const char* magic="OC_PETS_1";
struct Record {Aquatic::Kind kind=Aquatic::Kind::Cat;glm::vec3 position{};float health=0;Pets::State state;std::string effects;std::string custom_name;Animal_Lead::State leash;std::vector<Item_Stack> cargo;uint8_t llama_strength=0;Block_Types llama_carpet=Block_Types::Air;uint8_t collar=Pet_Collar::default_color;};
inline constexpr size_t max_cargo_bytes=15*(114+World_Transaction::item_codec_detail::max_coffer_bytes);
inline bool valid_cargo(const Record& r){
    if(!Pet_Collar::valid_for(r.kind,r.collar))return false;
    if(r.llama_carpet!=Block_Types::Air&&(r.kind!=Aquatic::Kind::Llama||r.state.baby||r.state.sitting||!Wool_Carpet::is(r.llama_carpet)))return false;
    if(r.llama_strength&&(r.kind!=Aquatic::Kind::Llama||!Llama_Tame::valid_strength(r.llama_strength)))return false;
    return r.cargo.empty()||(r.kind==Aquatic::Kind::Llama&&!r.state.baby&&!r.state.sitting&&Llama_Tame::valid_capacity(r.cargo.size())&&(!r.llama_strength||r.cargo.size()==3u*r.llama_strength));
}
inline void write(std::ostream& out,const Record& r){
    if(!valid_cargo(r)){out.setstate(std::ios::failbit);return;}
    std::string bytes;
    for(const auto& slot:r.cargo)if(!World_Transaction::item_codec_detail::put_stack(bytes,slot)){out.setstate(std::ios::failbit);return;}
    if(bytes.size()>max_cargo_bytes){out.setstate(std::ios::failbit);return;}
    if(!Animal_Lead::valid(r.leash)||(r.leash&&(!Aquatic::supports_lead(r.kind)||r.state.sitting))||
       (r.health<=0&&!(r.health==0&&(r.leash||!r.cargo.empty()||r.llama_carpet!=Block_Types::Air)))){out.setstate(std::ios::failbit);return;}
    auto p=r.position;auto s=r.state;
    out<<unsigned(r.kind)<<' '<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<r.health<<' '<<s.sitting<<' '<<s.love<<' '<<s.cooldown<<' '<<s.baby<<' '<<std::quoted(r.effects);
    Mob_Name_Tag::write_suffix(out,r.custom_name);
    if(r.leash)out<<" lead "<<unsigned(r.leash.mode)<<' '<<r.leash.paid<<' '<<r.leash.anchor.x<<' '<<r.leash.anchor.y<<' '<<r.leash.anchor.z;
    if(!r.cargo.empty()){
        out<<" pack "<<r.cargo.size()<<' ';
        constexpr char hex[]="0123456789abcdef";
        for(unsigned char c:bytes){out.put(hex[c>>4]);out.put(hex[c&15]);}
    }
    if(r.llama_strength)out<<" strength "<<unsigned(r.llama_strength);
    if(r.llama_carpet!=Block_Types::Air)out<<" carpet "<<unsigned(r.llama_carpet);
    if(r.collar!=Pet_Collar::default_color)out<<" collar "<<unsigned(r.collar);
    out<<'\n';
}
inline bool read(std::istream& in,Record& target){Record r;unsigned k,sit;auto& p=r.position;auto& s=r.state;
    if(!(in>>k>>p.x>>p.y>>p.z>>r.health>>sit>>s.love>>s.cooldown>>s.baby))return false;
    if(k>=unsigned(Aquatic::Kind::Count)||!Aquatic::tamable(static_cast<Aquatic::Kind>(k)))return false;
    if(sit>1||s.love>Pets::love_ticks||s.cooldown>Pets::cooldown_ticks||s.baby>Pets::grow_ticks||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(r.health)||r.health<0||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
    r.kind=static_cast<Aquatic::Kind>(k);r.health=std::min(r.health,Aquatic::get(r.kind).hp);
    s.tamed=true;s.sitting=sit!=0;if(r.kind==Aquatic::Kind::Llama&&s.sitting)return false;in>>std::ws;
    if(!in.eof()){
        if(!(in>>std::quoted(r.effects)))return false;
        in>>std::ws;
        if(!in.eof()&&in.peek()=='"'){
            if(!(in>>std::quoted(r.custom_name))||!Mob_Name_Tag::valid_name(r.custom_name))return false;
            in>>std::ws;
        }
        bool lead_seen=false,pack_seen=false,strength_seen=false,carpet_seen=false,collar_seen=false;
        while(!in.eof()){
            std::string tag;if(!(in>>std::setw(8)>>tag))return false;
            if(tag=="lead"&&!lead_seen){
                unsigned mode=0,paid=0;
                if(!(in>>mode>>paid>>r.leash.anchor.x>>r.leash.anchor.y>>r.leash.anchor.z)||mode<1||mode>2||paid>1)return false;
                r.leash.mode=Animal_Lead::Mode(mode);r.leash.paid=bool(paid);
                if(!Animal_Lead::valid(r.leash)||!Aquatic::supports_lead(r.kind)||s.sitting)return false;
                lead_seen=true;
            }else if(tag=="pack"&&!pack_seen&&r.kind==Aquatic::Kind::Llama){
                size_t count;std::string hex;
                if(!(in>>count>>std::setw(max_cargo_bytes*2+1)>>hex)||!Llama_Tame::valid_capacity(count)||hex.empty()||(hex.size()&1)||hex.size()>max_cargo_bytes*2)return false;
                auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
                std::string bytes;bytes.reserve(hex.size()/2);
                for(size_t i=0;i<hex.size();i+=2){int a=nibble(hex[i]),b=nibble(hex[i+1]);if(a<0||b<0)return false;bytes.push_back(char(a*16+b));}
                World_Transaction::detail::Reader reader{bytes};r.cargo.resize(count);
                for(auto& slot:r.cargo)if(!World_Transaction::item_codec_detail::get_stack(reader,slot))return false;
                if(!reader.remaining.empty())return false;
                pack_seen=true;
            }else if(tag=="strength"&&!strength_seen&&r.kind==Aquatic::Kind::Llama){
                unsigned strength;if(!(in>>strength)||!Llama_Tame::valid_strength(strength))return false;
                r.llama_strength=uint8_t(strength);strength_seen=true;
            }else if(tag=="carpet"&&!carpet_seen&&r.kind==Aquatic::Kind::Llama){
                unsigned item;if(!(in>>item)||item>65535||!Wool_Carpet::is(Block_Types(item)))return false;
                r.llama_carpet=Block_Types(item);carpet_seen=true;
            }else if(tag=="collar"&&!collar_seen&&Pet_Collar::canine(r.kind)){
                unsigned color;if(!(in>>color)||!Pet_Collar::valid(color))return false;
                r.collar=uint8_t(color);collar_seen=true;
            }else return false;
            in>>std::ws;
        }
    }
    if(r.kind==Aquatic::Kind::Llama&&!r.llama_strength&&!r.cargo.empty())r.llama_strength=uint8_t(r.cargo.size()/3);
    if(!valid_cargo(r)||(r.health<=0&&!r.leash&&r.cargo.empty()&&r.llama_carpet==Block_Types::Air))return false;
    target=std::move(r);return true;
}
}
