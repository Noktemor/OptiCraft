#pragma once
#include "world/chunks/Orgasm_Far_Voxel.h"
#include <array>
#include <bit>
#include <cstdint>
namespace Chunk_Residency {
// Per-cell row-major traversal. A direction/plane has monotonically
// increasing along-edge intervals. Merge only identical dry wall runs;
// the renderer may split the resulting run into the same material layers.
class Far_Wall_Run_Merger {
    struct Run {Far_Voxel_Patch p;int a,b;float lo;};
    std::array<std::array<Run,32>,4> pending_;
    std::array<uint32_t,4> active_{};
public:
    template<class Emit>
    void add(const Far_Voxel_Patch& p,int i,int j,int dir,int a,int b,float lo,Emit&& emit){
        const int at=dir<2?i:j;const uint32_t bit=uint32_t{1}<<at;
        auto& mask=active_[dir];auto& old=pending_[dir][at];
        const bool mergeable=!p.water&&!p.caveFloor&&a<b;
        if(mask&bit){
            if(mergeable&&old.b==a&&old.lo==lo&&old.p.top==p.top&&old.p.material==p.material&&
               old.p.w==p.w&&old.p.d==p.d&&
               (dir<2?old.p.x==p.x:old.p.z==p.z)){
                old.b=b;return;
            }
            emit(old.p,dir,old.a,old.b,old.lo);mask&=~bit;
        }
        if(!mergeable){emit(p,dir,a,b,lo);return;}
        old={p,a,b,lo};mask|=bit;
    }
    template<class Emit>
    void finish(Emit&& emit){
        for(int dir=0;dir<4;++dir){
            auto bits=active_[dir];while(bits){
                const int i=std::countr_zero(bits);bits&=bits-1;
                const auto& r=pending_[dir][i];emit(r.p,dir,r.a,r.b,r.lo);
            }
            active_[dir]=0;
        }
    }
};
}
