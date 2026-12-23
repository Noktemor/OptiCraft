#include "rendering/vulkan/visibility/GpuFrustum.h"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
using OptiCraft::Vulkan::GpuFrustum;
int main(){
    GpuFrustum f;
    // Clip x to >=0: border, margin, definitely outside.
    f.planes[0]={1,0,0,0};
    assert(f.maybeContainsFirstSection(0,0,0));
    assert(f.maybeContainsFirstSection(-1,0,0));
    assert(!f.maybeContainsFirstSection(-2,0,0));
    f.planes[0]={1,0,0,-36};
    assert(f.maybeContainsFirstSection(0,0,0)); // encoded misc padding
    f.planes[0]={1,0,0,-40};
    assert(!f.maybeContainsFirstSection(0,0,0));
    f.planes[5][0]=std::numeric_limits<float>::quiet_NaN();
    assert(f.maybeContainsFirstSection(0,0,0));
    f.planes[5]={};assert(f.maybeContainsFirstSection(INT32_MIN,0,0));
    assert(f.maybeContainsFirstSection(INT32_MAX,0,0));
    std::mt19937 rng(31337);std::uniform_int_distribution<int> pos(-2000,2000);
    std::uniform_real_distribution<float> n(-1,1),d(-50000,50000);
    size_t rejected=0;
    for(int i=0;i<200000;++i){
        const int x=pos(rng),y=pos(rng),z=pos(rng);
        for(auto& p:f.planes){float xx=n(rng),yy=n(rng),zz=n(rng);
            float l=std::sqrt(xx*xx+yy*yy+zz*zz);p={xx/l,yy/l,zz/l,d(rng)};}
        const bool maybe=f.maybeContainsFirstSection(x,y,z);
        if(f.containsChunk(x*32,y*32,z*32))assert(maybe);
        // Independent box-corner oracle: reject only when one plane puts
        // all eight conservatively expanded corners on its negative side.
        if(!maybe){
            ++rejected;bool outside=false;
            for(auto p:f.planes){
                bool all=true;
                for(int a:{-6,38})for(int b:{-6,38})for(int c:{-6,38})
                    all &= double(p[0])*(x*32+a)+double(p[1])*(y*32+b)+double(p[2])*(z*32+c)+p[3]<0;
                outside|=all;
            }
            assert(outside);
        }
    }
    assert(rejected>10000);
    std::cout<<"200000 expanded-box oracle checks, "<<rejected<<" definitely outside, safe boundary/NaN/extreme PASS\n";
}
