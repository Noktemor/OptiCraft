#pragma once

#include "utils/configs/Config_World.h"
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace Bed_Respawn {
struct Anchor {
    int x=0,y=0,z=0;
    int facing=0;
    constexpr bool operator==(const Anchor&) const = default;
};

inline constexpr int coordinate_limit=7'999'990; // exact half-cell feet and neighbor coordinates
constexpr bool valid(Anchor a) noexcept {
    return a.x>=-coordinate_limit&&a.x<=coordinate_limit&&a.z>=-coordinate_limit&&a.z<=coordinate_limit&&
           a.y>Config::world_min_y&&a.y<=Config::world_max_y-2&&a.facing>=0&&a.facing<=3;
}

inline std::string encode(Anchor a){
    if(!valid(a))return {};
    return "R1 "+std::to_string(a.x)+" "+std::to_string(a.y)+" "+std::to_string(a.z)+" "+std::to_string(a.facing);
}

inline std::optional<Anchor> decode(std::string_view row) noexcept {
    if(!row.starts_with("R1 ")||row.size()>48)return {};
    row.remove_prefix(3);
    Anchor a;
    for(int* value:{&a.x,&a.y,&a.z,&a.facing}){
        if(row.empty())return {};
        const auto end=row.find(' ');
        const auto token=row.substr(0,end);
        const auto [last,error]=std::from_chars(token.data(),token.data()+token.size(),*value);
        if(error!=std::errc{}||last!=token.data()+token.size()||
           (token.size()>1&&token[0]=='0')||(token.size()>1&&token[0]=='-'&&token[1]=='0'))return {};
        if(value==&a.facing){if(end!=std::string_view::npos)return {};}
        else {if(end==std::string_view::npos)return {};row.remove_prefix(end+1);}
    }
    return valid(a)?std::optional<Anchor>{a}:std::nullopt;
}
}
