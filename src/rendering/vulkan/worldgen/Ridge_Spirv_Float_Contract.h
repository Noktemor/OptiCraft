#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace OptiCraft::Vulkan::RidgeSpirv {
// Only for the generated exact Ridge compute shader, not a general SPIR-V
// rewriter. Keep the original untouched on malformed/conflicting input.
inline bool requireStrictFloat32(std::vector<uint32_t>& words){
    if(words.size()<6||words[0]!=0x07230203u||words[4]!=0u||words.back()!=((1u<<16)|56u))return false;
    constexpr uint32_t cap=17,ext=10,entry=15,mode=16,decorate=71;
    constexpr uint32_t denormPreserve=4464,signedZeroPreserve=4466,rte=4467;
    constexpr uint32_t modeDenorm=4459,modeSignedZero=4461,modeRte=4462;
    size_t capEnd=5,extEnd=5,entryEnd=0;uint32_t mainId=0;
    bool capsDone=false,extsDone=false;
    for(size_t i=5;i<words.size();){
        const uint32_t count=words[i]>>16,op=words[i]&0xffffu;
        if(!count||count>words.size()-i)return false;
        if(op==cap){
            if(capsDone||count!=2|| (words[i+1]>=4464&&words[i+1]<=4468))return false;
            capEnd=i+count;extEnd=capEnd;
        }else{capsDone=true;}
        if(op==ext){
            if(extsDone||count<2)return false;
            constexpr uint32_t floatControls[]{1599492179u,1599227979u,1634692198u,1868783476u,1869771886u,29548u};
            if(count==7&&std::equal(std::begin(floatControls),std::end(floatControls),words.begin()+i+1))return false;
            extEnd=i+count;
        }else if(op!=cap){extsDone=true;}
        if(op==entry){
            if(mainId||count<5||words[i+1]!=5||!words[i+2]||words[i+2]>=words[3])return false;
            mainId=words[i+2];entryEnd=i+count;
        }
        if(op==mode){
            if(!mainId||count<3||words[i+1]!=mainId)return false;
            if(words[i+2]>=4459&&words[i+2]<=4463)return false;
            entryEnd=i+count;
        }
        if(op==decorate&&count>=3&&words[i+2]==0)return false; // RelaxedPrecision
        i+=count;
    }
    if(!mainId||capEnd==5||entryEnd<=extEnd)return false;
    std::vector<uint32_t> patched=words;
    // Reverse insertion order preserves the original offsets.
    const uint32_t modes[]{(4u<<16)|mode,mainId,modeDenorm,32,(4u<<16)|mode,mainId,modeSignedZero,32,(4u<<16)|mode,mainId,modeRte,32};
    const uint32_t extension[]{(7u<<16)|ext,1599492179u,1599227979u,1634692198u,1868783476u,1869771886u,29548u};
    const uint32_t capabilities[]{(2u<<16)|cap,denormPreserve,(2u<<16)|cap,signedZeroPreserve,(2u<<16)|cap,rte};
    patched.insert(patched.begin()+entryEnd,std::begin(modes),std::end(modes));
    patched.insert(patched.begin()+extEnd,std::begin(extension),std::end(extension));
    patched.insert(patched.begin()+capEnd,std::begin(capabilities),std::end(capabilities));
    words.swap(patched);return true;
}
}
