#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>
#include <cstddef>

namespace Worldgen_Ridge {
inline constexpr uint32_t kHeightMaxPoints=193u*193u;
using Seeds=std::array<uint32_t,8>;
inline Seeds deriveSeeds(std::span<const int32_t> p)noexcept{
    Seeds s{};
    if(p.size()<8*2048)return s;
    for(uint32_t i=0;i<s.size();++i)s[i]=(uint32_t(p[i*2048])|(uint32_t(p[i*2048+1])<<11u))^(i*0xb4b82e39u);
    return s;
}
struct Height_Ticket {
    uint64_t worldEpoch=0,requestId=0;
    Seeds seeds{};
    int32_t x=0,z=0,step=4,width=0,height=0,minY=0,maxY=0;
    friend bool operator==(const Height_Ticket&,const Height_Ticket&)=default;
    bool valid()const noexcept{
        constexpr int64_t limit=100000000;
        return worldEpoch&&requestId&&step>=1&&step<=32&&width>=1&&height>=1&&
            width<=1024&&height<=1024&&uint64_t(width)*height<=kHeightMaxPoints&&minY<maxY&&
            minY>=-32768&&maxY<=32767&&x>=-limit&&z>=-limit&&
            int64_t(x)+int64_t(width-1)*step<=limit&&int64_t(z)+int64_t(height-1)*step<=limit;
    }
};
struct Height_Result {Height_Ticket request;std::vector<int32_t> heights;};
}
