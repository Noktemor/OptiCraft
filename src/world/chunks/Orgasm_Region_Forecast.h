#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
namespace Chunk_Residency {
// Fixed storage and earliest-contact ordering for regional preparation.
// Samples are actual predicted chunk columns, not arbitrary region centers.
struct Region_Prewarm_Plan {
    struct Sample{int x=0,z=0;friend bool operator==(const Sample&,const Sample&)=default;};
    struct Target{int x=0,z=0;float eta=0;std::array<Sample,4> sample{};size_t count=0;};
    static constexpr size_t capacity=12;
    std::array<Target,capacity> targets{};size_t count=0;
    static int region(int chunk)noexcept{return chunk/8-(chunk%8<0);}
    static int column(double block)noexcept{
        return int(std::clamp(std::floor(block/32.0),double(std::numeric_limits<int>::min()/32),
            double(std::numeric_limits<int>::max()/32)));
    }
    void offer(int x,int z,float time)noexcept{
        const int rx=region(x),rz=region(z);
        Target* target=nullptr;
        for(size_t i=0;i<count;++i)if(targets[i].x==rx&&targets[i].z==rz){target=&targets[i];break;}
        if(!target){
            if(count==capacity)return;
            target=&targets[count++];target->x=rx;target->z=rz;target->eta=time;
        }
        const Sample p{x,z};
        for(size_t i=0;i<target->count;++i)if(target->sample[i]==p)return;
        if(target->count<target->sample.size())target->sample[target->count++]=p;
        else target->sample.back()=p; // retain earliest samples plus latest crossing
    }
    static Region_Prewarm_Plan predict(int cx,int cz,float localX,float localZ,float vx,float vz,float horizon)noexcept{
        Region_Prewarm_Plan plan;
        if(!std::isfinite(vx))vx=0;if(!std::isfinite(vz))vz=0;
        if(!std::isfinite(horizon))horizon=.35f;
        if(!std::isfinite(localX))localX=16.f;if(!std::isfinite(localZ))localZ=16.f;
        const double startX=double(cx)*32+std::clamp(double(localX),0.0,31.999),
                     startZ=double(cz)*32+std::clamp(double(localZ),0.0,31.999);
        const float lead=std::clamp(horizon+.45f,.45f,1.75f);
        const double distance=std::max(std::abs(double(vx)),std::abs(double(vz)))*lead;
        const size_t steps=size_t(std::clamp(std::ceil(distance/16.0),1.0,128.0));
        constexpr int halo[9][2]={{0,0},{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{-1,1},{1,-1},{1,1}};
        for(size_t i=0;i<=steps;++i){
            const float t=lead*float(i)/float(steps);
            const int x=column(startX+double(vx)*t),z=column(startZ+double(vz)*t);
            for(const auto& d:halo)plan.offer(x+d[0],z+d[1],t);
        }
        return plan;
    }
};
}
