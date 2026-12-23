#pragma once
#include "mobs/Village_Watch.h"
#include "mobs/Wild_Mob_Save.h"
#include <array>
#include <locale>
#include <sstream>

namespace Village_Watch_Save {
inline constexpr const char* magic="OC_VILLAGE_WATCH_1";
using Record=Wild_Mob_Save::Record;
struct Snapshot {
    int day=-1;
    glm::ivec3 street{};
    unsigned left=0;
    std::array<Record,Village_Watch::wave_size> bodies{};
    unsigned count=0;
};
inline bool valid(const Snapshot& s) {
    if(s.day<2||s.day%3!=2||s.count>s.bodies.size())return false;
    if(!s.count)return s.left==0&&s.street==glm::ivec3(0);
    if(!s.left||s.left>Village_Watch::duration||!Village_Watch::valid_cell(s.street))return false;
    for(unsigned i=0;i<s.count;++i){
        const auto& r=s.bodies[i];
        if(r.group!=Wild_Mob_Save::Group::Hostile||r.kind!=0||r.tier!=2||
           r.compound_id||r.recoverable_armor||!r.equipment_extra.empty()||
           std::ranges::any_of(r.equip,[](unsigned v){return v!=0;})||
           !Wild_Mob_Save::valid(r)||!Village_Watch::within(s.street,r.position,Village_Watch::retire_distance,18.f))return false;
    }
    return s.count<2||glm::distance(s.bodies[0].position,s.bodies[1].position)>.025f;
}
inline void write(std::ostream& out,const Snapshot& s) {
    if(!valid(s)){out.setstate(std::ios::failbit);return;}
    out<<magic<<'\n'<<s.day<<' '<<s.left<<' '<<s.street.x<<' '<<s.street.y<<' '<<s.street.z<<' '<<s.count<<'\n';
    for(unsigned i=0;i<s.count;++i)Wild_Mob_Save::write(out,s.bodies[i],10);
}
inline bool read(std::istream& in,Snapshot& dest) {
    std::string line;
    const auto next=[&]{
        line.clear();char c=0;
        while(in.get(c)&&c!='\n'){if(line.size()>=8192)return false;line+=c;}
        return c=='\n';
    };
    if(!next()||line!=magic||!next())return false;
    Snapshot s;
    std::istringstream header(line);header.imbue(std::locale::classic());
    if(!(header>>s.day>>s.left>>s.street.x>>s.street.y>>s.street.z>>s.count)||
       s.count>s.bodies.size())return false;
    header>>std::ws;if(!header.eof())return false;
    for(unsigned i=0;i<s.count;++i){
        if(!next())return false;
        std::istringstream payload(line);payload.imbue(std::locale::classic());
        if(!Wild_Mob_Save::read(payload,s.bodies[i],10))return false;
    }
    if(in.peek()!=std::char_traits<char>::eof()||in.bad()||!valid(s))return false;
    dest=std::move(s);return true;
}
}
