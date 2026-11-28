// CPU-only microbenchmark of one integer lattice noise vs the legacy 3D simplex.
// Not a frame-time/GPU-performance measurement. Run optimized (-O3).
#include "world/generation/Fixed_Worldgen_Material.h"
#include "OpenSimplex2S.h"
#include <chrono>
#include <cstdint>
#include <iostream>
#include <array>
#include <algorithm>
using Clock=std::chrono::steady_clock;
int main(){
    constexpr int N=120000;
    auto* env=initOpenSimplex();auto* grad=newOpenSimplexGradients(env,1779417321);
    volatile uint32_t sink=0;
    std::array<double,5> a{},b{};
    for(int round=0;round<5;++round){
        auto start=Clock::now();uint32_t sum=0;
        for(int j=0;j<N;++j){int x=j%473-236,y=j%197-98,z=(j*7)%633-316;
            sum+=Fixed_Worldgen_Material::noise3(x,y,z,1779417321u,Fixed_Worldgen_Material::salt_ore);}
        a[round]=std::chrono::duration<double,std::milli>(Clock::now()-start).count();sink=sink^sum;
        start=Clock::now();sum=0;
        for(int j=0;j<N;++j){int x=j%473-236,y=j%197-98,z=(j*7)%633-316;
            double n=noise3_XZBeforeY(env,grad,x*.11,y*.11,z*.11);
            sum+=static_cast<uint32_t>(32767*(n+1.0));}
        b[round]=std::chrono::duration<double,std::milli>(Clock::now()-start).count();sink=sink^sum;
    }
    std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
    std::cout<<"fixed one noise median ms "<<a[2]<<"; legacy OpenSimplex3D median ms "<<b[2]
             <<"; ratio "<<(b[2]/a[2])<<"; checksum "<<sink<<"\n";
}
