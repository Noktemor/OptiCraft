#pragma once
#include "utils/configs/Config_World.h"
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Storm_Raid_State {
enum class Phase : uint8_t {None,Waiting,Warning,Spent};
struct State {
    Phase phase=Phase::None;
    int x=0,y=0,z=0;
    unsigned ticks=0;
    uint64_t id=0;
    constexpr bool operator==(const State&)const noexcept=default;
};
inline constexpr unsigned max_warning_ticks=24;
inline constexpr int horizontal_limit=8'000'000;
inline constexpr State spent{Phase::Spent};
inline constexpr bool valid(const State& s) noexcept {
    if(s.phase==Phase::None||s.phase==Phase::Spent)
        return !s.x&&!s.y&&!s.z&&!s.ticks&&!s.id;
    if(s.phase!=Phase::Waiting&&s.phase!=Phase::Warning)return false;
    if(!s.id||s.x < -horizontal_limit||s.x>horizontal_limit||
       s.z < -horizontal_limit||s.z>horizontal_limit||
       s.y<Config::world_min_y||s.y>Config::world_max_y)return false;
    return s.phase==Phase::Waiting?s.ticks==0:s.ticks>0&&s.ticks<=max_warning_ticks;
}
inline constexpr bool offer(State& s,int x,int y,int z,uint64_t id) noexcept {
    const State candidate{Phase::Waiting,x,y,z,0,id};
    if(s!=State{}||!valid(candidate))return false;
    s=candidate;return true;
}
inline constexpr bool begin(State& s,unsigned ticks) noexcept {
    if(s.phase!=Phase::Waiting||!valid(s)||ticks==0||ticks>max_warning_ticks)return false;
    s.phase=Phase::Warning;s.ticks=ticks;return true;
}
inline constexpr bool forfeit(State& s) noexcept {
    if((s.phase!=Phase::Waiting&&s.phase!=Phase::Warning)||!valid(s))return false;
    s=spent;return true;
}
// Leave the last tick pending until caller commits both actors.
inline constexpr bool advance(State& s) noexcept {
    if(s.phase!=Phase::Warning||!valid(s)||s.ticks<=1)return false;
    --s.ticks;return true;
}
inline constexpr bool consume(State& s) noexcept {
    if(s.phase!=Phase::Warning||!valid(s)||s.ticks!=1)return false;
    s=spent;return true;
}
// None is omitted entirely by the outer world schema. Present empty is corrupt.
inline std::string encode(const State& s){
    if(!valid(s)||s.phase==Phase::Spent)return "S1 S";
    if(s.phase==Phase::None)return {};
    std::string out=s.phase==Phase::Waiting?"S1 P ":"S1 W ";
    auto append=[&](auto value){
        char token[24];const auto end=std::to_chars(token,token+sizeof(token),value).ptr;
        out.append(token,end);
    };
    append(s.x);out+=' ';append(s.y);out+=' ';append(s.z);out+=' ';append(s.ticks);out+=' ';append(s.id);
    return out;
}
inline State decode(std::optional<std::string_view> input) noexcept {
    if(!input)return {};
    auto text=*input;
    if(text=="S1 S")return spent;
    if(text.size()>72||(!text.starts_with("S1 P ")&&!text.starts_with("S1 W ")))return spent;
    State s{text[3]=='P'?Phase::Waiting:Phase::Warning};
    text.remove_prefix(5);
    auto parse=[&](auto& value,bool last=false){
        const auto space=text.find(' ');
        if(last!=(space==std::string_view::npos))return false;
        const auto field=text.substr(0,space);
        if(field.empty()||(field.size()>1&&field.front()=='0')||field.starts_with("-0"))return false;
        const auto result=std::from_chars(field.data(),field.data()+field.size(),value);
        if(result.ec!=std::errc{}||result.ptr!=field.data()+field.size())return false;
        if(!last)text.remove_prefix(space+1);
        return true;
    };
    if(!parse(s.x)||!parse(s.y)||!parse(s.z)||!parse(s.ticks)||!parse(s.id,true)||!valid(s))return spent;
    return s;
}
}
