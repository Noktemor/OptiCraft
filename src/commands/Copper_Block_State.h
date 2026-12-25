#pragma once
#include "world/blocks/Block_Types.h"
#include "world/blocks/Glazed_Tiles.h"
#include <string_view>
#include <optional>
#include "world/logic/Copper_Wire_Topology.h"

namespace Copper_Block_State {
using B=Block_Types;
struct State {B type;uint8_t meta=0,mask=0;std::optional<uint8_t> wire_arms;std::optional<bool> repeater_powered;};

// Java names are command aliases only. Block and item IDs remain native.
inline std::optional<B> alias(std::string_view name){
    if(name=="air")return B::Air;
    if(name=="stone")return B::Stone;
    if(name=="observer")return B::Observer;
    if(name=="piston")return B::Piston;
    if(name=="sticky_piston")return B::Sticky_Piston;
    if(name=="repeater")return B::Repeater;
    if(name=="comparator")return B::Copper_Meter;
    if(name=="redstone_torch")return B::Signal_Clamp;
    if(name=="redstone_lamp")return B::Copper_Lamp;
    if(name=="redstone_wire")return B::Copper_Wire;
    if(name=="redstone_block")return B::Copper_Cell;
    if(name=="copper_bulb")return B::Memory_Lantern;
    if(name=="dropper")return B::Copper_Dropper;
    if(name=="dispenser")return B::Copper_Dispenser;
    return Glazed_Tiles::java_alias(name);
}
template<class Lookup>
std::optional<State> parse(std::string_view text,Lookup lookup){
    const bool java=text.starts_with("minecraft:");
    if(java)text.remove_prefix(10);
    const auto bracket=text.find('[');
    const auto name=text.substr(0,bracket);
    if(name.empty())return {};
    auto type=alias(name);
    if(!type&&!java)type=lookup(name);
    if(!type)return {};
    const bool diode=*type==B::Repeater||*type==B::Copper_Meter;
    const bool pattern=Glazed_Tiles::push_only(*type);
    const bool directional=*type==B::Piston||*type==B::Sticky_Piston||*type==B::Observer||
        *type==B::Copper_Dropper||*type==B::Copper_Dispenser;
    State state{*type};
    // Java's command default is an isolated point. Native placement/stored
    // metas keep their existing cross preference and wall mount.
    const bool java_wire=name=="redstone_wire";
    if(java_wire)state.meta=Copper_Wire_Topology::dot_bit;
    uint8_t wire_seen=0,wire_sides=0;
    if(name=="redstone_torch")state.meta=3; // floor attachment
    if(java&&diode)state.meta=2; // Java default rear input faces north.
    if(bracket==text.npos)return state;
    if(!text.ends_with(']'))return {};
    text=text.substr(bracket+1,text.size()-bracket-2);
    if(text.empty()||text.ends_with(','))return {};
    while(!text.empty()){
        const auto comma=text.find(',');
        const auto pair=text.substr(0,comma);
        const auto eq=pair.find('=');
        if(eq==pair.npos)return {};
        const auto key=pair.substr(0,eq),value=pair.substr(eq+1);
        uint8_t mask=0,bits=0;
        if(java_wire){
            constexpr std::string_view names[]{"north","east","south","west"};
            unsigned d=0;while(d<4&&names[d]!=key)++d;
            if(d==4||(value!="none"&&value!="side")||(wire_seen&(1u<<d)))return {};
            wire_seen|=uint8_t(1u<<d);
            if(value=="side")wire_sides|=uint8_t(1u<<d);
        }else if(key=="facing"&&(diode||directional||pattern)){
            constexpr std::string_view dirs[]{"north","east","south","west","up","down"};
            unsigned d=0;
            while(d<6&&dirs[d]!=value)++d;
            if(d>=6||((diode||pattern)&&d>=4))return {};
            mask=(diode||pattern)?3:7;
            // Java stores the input direction for diodes. OptiCraft stores output.
            bits=uint8_t(diode?(d+2)%4:d);
        }else if(key=="powered"&&*type==B::Repeater&&(value=="true"||value=="false")){
            if(state.repeater_powered)return {};
            state.repeater_powered=value=="true";
            state.type=*state.repeater_powered?B::Repeater_On:B::Repeater;
        }else if(key=="delay"&&*type==B::Repeater&&value.size()==1&&value[0]>='1'&&value[0]<='4'){
            mask=12;bits=uint8_t((value[0]-'1')<<2);
        }else if(key=="mode"&&*type==B::Copper_Meter&&(value=="compare"||value=="subtract")){
            mask=4;bits=value=="subtract"?4:0;
        }else return {};
        if(state.mask&mask)return {};
        state.meta=uint8_t((state.meta&~mask)|bits);
        state.mask|=mask;
        if(comma==text.npos)break;
        text.remove_prefix(comma+1);
    }
    // Only the two supported resolved shapes. Arbitrary forced side/up
    // states and power writes cannot be represented by the native model.
    if(java_wire){
        if(wire_seen!=15u||(wire_sides!=0u&&wire_sides!=15u))return {};
        state.wire_arms=wire_sides;
        state.meta=wire_sides?0u:Copper_Wire_Topology::dot_bit;
    }
    return state;
}
}
