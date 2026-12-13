#pragma once
#include "entities/player/Inventory.h"
#include <glm/vec3.hpp>
#include <iomanip>
#include <optional>
#include <istream>
#include <ostream>

namespace Mob_Name_Tag {
struct Label { glm::vec3 anchor; std::string text; float aim_distance; };

inline bool valid_name(const std::string& name) {
    // 24 visible characters: supported Cyrillic glyphs need at most two UTF-8 bytes.
    return name.size()<=48 && sanitize_item_name(name)==name;
}
inline void write_suffix(std::ostream& out,const std::string& name) {
    if(!name.empty()) out<<' '<<std::quoted(name);
}
inline bool read_suffix(std::istream& in,std::string& name) {
    in>>std::ws;
    if(in.eof()) {name.clear();return !in.bad();}
    std::string value;
    if(in.peek()!='"'||!(in>>std::quoted(value))||!valid_name(value)) return false;
    in>>std::ws;
    if(!in.eof())return false;
    name=std::move(value);
    return true;
}
template<class Commit> bool apply(std::string* target,const Item_Stack& item,Commit&& commit) {
    if(!target || item.type!=Block_Types::Mob_Name_Tag || item.count!=1 ||
       item.custom_name.empty() || item.custom_name==*target || !valid_name(item.custom_name)) return false;
    auto prepared=item.custom_name; // allocations precede the commit
    return commit([&] {target->swap(prepared);return true;});
}
}
