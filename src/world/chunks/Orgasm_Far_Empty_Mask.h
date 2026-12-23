#pragma once
#include "world/chunks/Orgasm_Far_Saved.h"
#include <array>
#include <vector>
#include <span>
#include <algorithm>
#include <climits>
namespace Chunk_Residency {
// Distinct headers ensure capacity reuse cannot expose an old sparse table.
// Four words per slot (x,y,z,occupied), unsigned wrap matches GLSL.
inline constexpr uint32_t farEmptyMask=0x4f434645u,farEmptySections=0x4f434654u;
inline constexpr uint32_t farEmptySlots=64;
inline uint32_t far_empty_hash(int x,int y,int z)noexcept{
    uint32_t h=uint32_t(x)*0x9e3779b9u^uint32_t(y)*0x85ebca6bu^uint32_t(z)*0xc2b2ae35u;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;return h;
}
inline bool append_far_empty_mask(std::vector<uint32_t>& words,
        const std::vector<Far_Saved_Empty>& empty,bool sectionMode){
    if(words.empty()||empty.empty()||empty.size()>farEmptySlots/2)return false;
    std::array<uint32_t,farEmptySlots*4> table{};
    for(const auto& e:empty){
        uint32_t slot=far_empty_hash(e.x,e.y,e.z)&(farEmptySlots-1u);
        for(uint32_t n=0;n<farEmptySlots;++n,slot=(slot+1u)&(farEmptySlots-1u)){
            auto* p=table.data()+slot*4u;
            if(!p[3]){p[0]=uint32_t(e.x);p[1]=uint32_t(e.y);p[2]=uint32_t(e.z);p[3]=1;break;}
            if(p[0]==uint32_t(e.x)&&p[1]==uint32_t(e.y)&&p[2]==uint32_t(e.z))break;
        }
    }
    words[0]=sectionMode?farEmptySections:farEmptyMask;
    words.insert(words.end(),table.begin(),table.end());return true;
}
inline constexpr uint32_t farCutMask=0x4f434655u,farCutSections=0x4f434656u;
// Table tags: 0 unused, 1 full empty, 2+ index into packed 1024-byte
// per-section cutoff array. A min/max section-Y pair bounds shader work.
inline bool append_far_cut_mask(std::vector<uint32_t>& words,
        const std::vector<Far_Saved_Empty>& empty,
        std::span<const Far_Saved_Cut* const> cuts,bool sectionMode){
    if(words.empty()||cuts.empty()||empty.size()+cuts.size()>farEmptySlots/2)return false;
    std::array<uint32_t,farEmptySlots*4> table{};
    int minY=INT_MAX,maxY=INT_MIN;
    const auto add=[&](int x,int y,int z,uint32_t tag){
        minY=std::min(minY,y);maxY=std::max(maxY,y);
        uint32_t slot=far_empty_hash(x,y,z)&(farEmptySlots-1u);
        for(uint32_t n=0;n<farEmptySlots;++n,slot=(slot+1u)&(farEmptySlots-1u)){
            auto* p=table.data()+slot*4u;
            if(!p[3]){p[0]=uint32_t(x);p[1]=uint32_t(y);p[2]=uint32_t(z);p[3]=tag;return;}
            if(p[0]==uint32_t(x)&&p[1]==uint32_t(y)&&p[2]==uint32_t(z))return;
        }
    };
    for(auto& e:empty)add(e.x,e.y,e.z,1);
    for(size_t i=0;i<cuts.size();++i){const auto& c=*cuts[i];add(c.x,c.y,c.z,uint32_t(i+2));}
    words.reserve(words.size()+2+farEmptySlots*4+cuts.size()*256);
    words[0]=sectionMode?farCutSections:farCutMask;
    words.push_back(uint32_t(minY));words.push_back(uint32_t(maxY));
    words.insert(words.end(),table.begin(),table.end());
    for(auto* c:cuts)for(size_t i=0;i<c->top.size();i+=4)
        words.push_back(uint32_t(c->top[i])|(uint32_t(c->top[i+1])<<8)|(uint32_t(c->top[i+2])<<16)|(uint32_t(c->top[i+3])<<24));
    return true;
}
}
