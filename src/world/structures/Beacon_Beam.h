#pragma once
#include "world/blocks/Glass_Panes.h"
#include <glm/vec3.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace Beacon_Beam {
// Frame snapshots carry only these compact, immutable visual spans.
struct Segment {glm::ivec3 bottom{}; int height=0; uint32_t pigment=0;};
inline constexpr std::array<uint32_t,16> filters{
    0xffffff,0xf58b34,0xbe51c6,0x7fc2f6,0xfad53f,0x99cf48,0xfda8c6,0x545a63,
    0xabb0b1,0x3695b4,0x7b48af,0x375ab2,0x8d5f38,0x488247,0xc43746,0x2b2f35
};
constexpr int index(Block_Types b) noexcept {
    return Glass_Panes::colored_glass(b)?int(unsigned(b)-Glass_Panes::glass_first):
           Glass_Panes::colored_pane(b)?int(unsigned(b)-Glass_Panes::pane_first):-1;
}
constexpr uint32_t blend(uint32_t a,uint32_t b) noexcept {
    return ((((a>>16)&255u)+((b>>16)&255u))/2u<<16)|
           ((((a>>8)&255u)+((b>>8)&255u))/2u<<8)|
           (((a&255u)+(b&255u))/2u);
}
template<class Read>
void append(std::vector<Segment>& out,glm::ivec3 cell,int exclusive_top,Read&& read){
    const int low=cell.y+1;
    if(low>=exclusive_top)return;
    int start=low;uint32_t color=0xffffff; bool filtered=false;
    const auto emit=[&](int end){if(end>start)out.push_back({{cell.x,start,cell.z},end-start,color==0xffffff?0u:0x01000000u|color});};
    for(int y=low;y<exclusive_top;++y){
        const int i=index(read(y));if(i<0)continue;
        const uint32_t next=filtered?blend(color,filters[size_t(i)]):filters[size_t(i)];
        filtered=true;
        if(next==color)continue;
        emit(y);start=y;color=next;
    }
    emit(exclusive_top);
}
}
