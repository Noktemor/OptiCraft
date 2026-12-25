#pragma once
#include <cstdint>
#include <charconv>
#include "utils/configs/Config_World.h"
#include <cmath>
#include <string>
#include <sstream>
#include <optional>
#include <iomanip>
#include <limits>
#include <locale>
namespace Weather_Save {
struct State {
    unsigned kind=0;
    float seconds=0;
    std::uint32_t episode=0,remaining=0,until=0;
    std::uint64_t serial=0;
    bool directed=false;
    bool operator==(const State&)const=default;
};
inline bool valid(const State& s)noexcept{
    if(s.kind>2||!std::isfinite(s.seconds)||s.seconds<=0.f||s.seconds>Config::weather_max_duration)return false;
    if(s.remaining==0)return s.until==0&&!s.directed;
    return s.kind==2&&s.remaining<=1899&&s.until>0&&s.until<=539;
}
inline std::string encode(const State& s){
    if(!valid(s))return {};
    std::ostringstream o;o.imbue(std::locale::classic());
    o<<"WC1 "<<s.kind<<' '<<std::setprecision(std::numeric_limits<float>::max_digits10)<<s.seconds
        <<' '<<s.episode<<' '<<s.remaining<<' '<<s.until<<' '<<s.serial<<' '<<unsigned(s.directed);
    return o.str();
}
template<class T>bool number(const std::string& token,T& value){
    const auto parsed=std::from_chars(token.data(),token.data()+token.size(),value);
    return parsed.ec==std::errc{}&&parsed.ptr==token.data()+token.size();
}
inline std::optional<State> decode(const std::string& text){
    if(text.size()>128)return {};
    std::istringstream i(text);i.imbue(std::locale::classic());std::string tag,kind,seconds,episode,remaining,until,serial,direction,extra;
    State s;unsigned directed=0;
    if(!(i>>tag>>kind>>seconds>>episode>>remaining>>until>>serial>>direction)||tag!="WC1"||(i>>extra))return {};
    if(!number(kind,s.kind)||!number(seconds,s.seconds)||!number(episode,s.episode)||!number(remaining,s.remaining)||
       !number(until,s.until)||!number(serial,s.serial)||!number(direction,directed)||directed>1)return {};
    s.directed=directed!=0;
    return valid(s)?std::optional<State>(s):std::nullopt;
}
}
