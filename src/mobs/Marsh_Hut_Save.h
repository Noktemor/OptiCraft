#pragma once
#include "mobs/Wild_Mob_Save.h"
#include "world/structures/Marsh_Hut.h"
#include <glm/glm.hpp>
#include <array>
#include <map>
#include <optional>

namespace Marsh_Hut_Save {
using Key=std::array<int,3>;
using Row=std::optional<Wild_Mob_Save::Record>;
using Ledger=std::map<Key,Row>;
inline constexpr const char* magic="OC_MARSH_HUTS_1";
inline constexpr unsigned witch_kind=5, cap=4096, row_limit=65536;
inline constexpr Key key(glm::ivec3 p) noexcept {return {p.x,p.y,p.z};}
inline constexpr glm::ivec3 pos(const Key& k) noexcept {return {k[0],k[1],k[2]};}
inline bool valid_key(const Key& k) noexcept {
    const auto p=pos(k);
    return std::abs(int64_t(p.x))<=9999900&&std::abs(int64_t(p.z))<=9999900&&
           p.y>=Config::world_min_y+4&&p.y<=Config::world_max_y-4;
}
inline bool valid(const Key& home,const Wild_Mob_Save::Record& r) {
    using namespace Wild_Mob_Save;
    return valid_key(home)&&r.group==Group::Hostile&&r.kind==witch_kind&&r.tier==2&&
           !r.compound_id&&valid(r)&&valid_equipment(r)&&
           Marsh_Hut::horizontal_squared(r.position,Marsh_Hut::feet(pos(home)))<=256.f*256.f;
}
// Active and defeated rows use the same empty runtime slot. Only the owner
// supplies an active snapshot; on disk an empty slot means permanently spent.
inline void write_row(std::ostream& out,const Key& home,const Row& row) {
    if(!valid_key(home)||(row&&!valid(home,*row))){out.setstate(std::ios::failbit);return;}
    out<<home[0]<<' '<<home[1]<<' '<<home[2]<<' '<<unsigned(bool(row));
    if(row){out.put(' ');Wild_Mob_Save::write(out,*row,10);}
    else out.put('\n');
}
inline bool read(std::istream& in,Ledger& rows) {
    // Bounded parsing; no partial acceptance. Treat unreadable/corrupt ledgers
    // as unavailable so an unknown prior death never permits a fresh actor.
    Ledger loaded;
    std::string line;
    const auto read_line=[&]{
        line.clear();char c=0;
        while(in.get(c)&&c!='\n'){
            if(line.size()>=row_limit)return false;
            line.push_back(c);
        }
        return c=='\n';
    };
    if(!read_line()||line!=magic||!read_line())return false;
    std::istringstream meta(line);
    unsigned count=0;
    if(!(meta>>count)||count>cap)return false;
    meta>>std::ws;if(!meta.eof())return false;
    for(unsigned i=0;i<count;++i){
        if(!read_line())return false;
        std::istringstream token(line);
        Key k{};unsigned live=0;
        if(!(token>>k[0]>>k[1]>>k[2]>>live)||live>1||!valid_key(k))return false;
        Row row;
        if(live){
            row.emplace();
            if(!Wild_Mob_Save::read(token,*row,10)||!valid(k,*row))return false;
        }else{token>>std::ws;if(!token.eof())return false;}
        if(!loaded.emplace(k,std::move(row)).second)return false;
    }
    if(in.peek()!=std::char_traits<char>::eof()||in.bad())return false;
    rows=std::move(loaded);return true;
}
}
