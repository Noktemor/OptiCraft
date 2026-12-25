#pragma once
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/animals/Sheep_Fleece.h"
#include <array>
#include <algorithm>
#include <optional>
namespace Leather_Dye {
// Existing pigment icons' representative colors (median of the brighter half
// of their opaque source pixels). The same ID order is used by sheep/wool.
using RGB=std::array<unsigned,3>;
inline constexpr std::array<RGB,16> palette{{
    {241,241,229},{245,139,52},{190,81,198},{127,194,246},
    {250,213,63},{153,207,72},{253,168,198},{84,90,99},
    {171,176,177},{54,149,180},{123,72,175},{55,90,178},
    {141,95,56},{72,130,71},{196,55,70},{43,47,53}
}};
constexpr RGB unpack(uint32_t color) noexcept {return {(color>>16)&255u,(color>>8)&255u,color&255u};}
constexpr uint32_t pack(RGB c) noexcept {return leather_color_flag|(c[0]<<16)|(c[1]<<8)|c[2];}
template<class Grid> std::optional<Item_Stack> plan(const Grid& grid){
    const Item_Stack* armor=nullptr;
    RGB sum{};unsigned brightness=0,samples=0,dyes=0;
    const auto add=[&](RGB c){for(unsigned k=0;k<3;++k)sum[k]+=c[k];brightness+=std::max({c[0],c[1],c[2]});++samples;};
    for(const auto& s:grid){
        if(s.is_empty())continue;
        if(leather_armor(s.type)){
            if(armor||s.count!=1||!valid_leather_color(s)||!valid_anvil_work(s)||!Enchanting::valid_attachment_ranks(s))return {};
            armor=&s;
        }else{
            const auto d=Sheep_Fleece::dye_color(s.type);
            if(d<0||!Item_Stack_Transfer::same(s,Item_Stack{s.type,1}))return {};
            add(palette[d]);++dyes;
        }
    }
    if(!armor||!dyes)return {};
    if(armor->leather_color)add(unpack(armor->leather_color));
    // Preserve the average brightness while mixing all channels; integer
    // arithmetic makes input placement irrelevant and avoids FP discrepancy.
    const unsigned greatest=std::max({sum[0],sum[1],sum[2]});
    RGB color{};if(greatest){
        const unsigned denominator=greatest*samples;
        for(unsigned k=0;k<3;++k)color[k]=(sum[k]*brightness+denominator/2)/denominator;
    }
    Item_Stack result=*armor;result.leather_color=pack(color);return result;
}
template<class Grid> void pay(Grid& grid) noexcept {
    for(auto& s:grid)if(!s.is_empty()&&--s.count<=0)s={};
}
}
