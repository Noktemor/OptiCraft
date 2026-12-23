#pragma once
#include "world/blocks/Block_Types.h"
#include "world/logic/Copper_Meter.h"
#include <array>
#include <cstdint>

namespace Jungle_Shrine_Puzzle {
using B=Block_Types;
struct Position{int x,y,z;};
struct Write{Position p;B type;uint8_t meta=0;};
inline constexpr Position door{22,6,21}, sun{22,6,23}, shade{24,6,22},
    meter{22,6,22}, flank{23,6,22}, clue{27,6,24};
inline constexpr B gate=B(430), clue_sign=B(287), insulating_glass=B(260); // Registry IDs.
inline constexpr uint8_t lever_floor=3; // Stock Logic_Manager floor placement.
// Same hidden and public chests and no new terrain footprint. B starts on:
// the first lever alone is a valid wrong attempt (rear 15, flank 15).
// Glass isolates the flank. A covered dogleg keeps the original chest out of
// sight through the stock door window, without changing generic interaction.
inline constexpr std::array<Write,37> cells=[] {
    std::array<Write,37> out{};
    unsigned i=0;
    auto add=[&](Position p,B type,uint8_t meta=0){out.at(i++)={p,type,meta};};
    add(door,gate,Block_Meta::facing_north);
    add({22,7,21},gate,uint8_t(Block_Meta::facing_north|8u));
    add({23,6,21},insulating_glass);
    add(meter,B::Copper_Meter,uint8_t(Block_Meta::facing_north|Copper_Meter::subtract_bit));
    add(flank,B::Copper_Wire);
    add(sun,B::Lever,lever_floor);
    add(shade,B::Lever_On,lever_floor);
    add({22,5,23},B::Sun_Stone);
    add({24,5,22},B::Dark_Prismarine);
    add({21,6,23},B::Torch);
    add(clue,clue_sign,Block_Meta::facing_south);
    for(int y=6;y<=7;++y){
        add({22,y,20},B::Air);
        for(int x=22;x<=24;++x) add({x,y,19},B::Air);
    }
    for(int y=7;y<=8;++y) add({23,y,20},B::Mossy_Stone);
    for(int z=19;z<=21;++z) for(int y=6;y<=8;++y) add({21,y,z},B::Mossy_Stone);
    for(int z=19;z<=20;++z) for(int x=22;x<=25;++x)
        if(x!=24 || z!=20) add({x,9,z},B::Mossy_Stone); // Keep existing lamp.
    if(i!=out.size()) throw "Jungle shrine puzzle patch has the wrong length";
    return out;
}();
}
