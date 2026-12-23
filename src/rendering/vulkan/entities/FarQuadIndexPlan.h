#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace OptiCraft::Vulkan {
// All overview geometry is made of complete quads using one winding.
// A compact 16-bit prefix pattern is enough for every spatial draw band.
struct FarQuadIndexPlan {
    static constexpr uint32_t kQuads=16384;
    static constexpr uint32_t kIndices=kQuads*6;
    static constexpr uint32_t kBytes=kIndices*sizeof(uint16_t);
    static constexpr bool valid(uint32_t first,uint32_t count,uint32_t sourceCount) noexcept {
        return first<=sourceCount&&count<=sourceCount-first&&first%6==0&&count%6==0&&sourceCount%6==0&&
               uint64_t(sourceCount/6)*4<=std::numeric_limits<int32_t>::max();
    }
    static constexpr std::array<uint16_t,6> quad(uint32_t n)noexcept{
        const auto b=n*4;
        return {uint16_t(b),uint16_t(b+1),uint16_t(b+2),uint16_t(b),uint16_t(b+2),uint16_t(b+3)};
    }
    template<class Draw> static bool each(uint32_t first,uint32_t count,uint32_t sourceCount,Draw&& draw){
        if(!valid(first,count,sourceCount))return false;
        while(count){
            const uint32_t n=std::min(count,kIndices);
            const int32_t base=int32_t((first/6)*4u);
            draw(n,base);
            first+=n;count-=n;
        }
        return true;
    }
};
static_assert(FarQuadIndexPlan::quad(FarQuadIndexPlan::kQuads-1)[5]==UINT16_MAX);
}
