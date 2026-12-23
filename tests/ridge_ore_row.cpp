#include "world/generation/Ridge_Ore_Row.h"
#include "world/generation/RidgeNoise.hpp"
#include "world/generation/Ore_Heights_Ridge.h"
#include <cstdio>
#include <random>

namespace {
constexpr std::array<std::uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
// Scalar classifier from algorithm 6 before row batching.
std::uint32_t reference(std::uint32_t seed,int x,int y,int z,int depth,bool badlands,bool forest) {
        const auto stone=ids[depth>=250?1:0];
        if(y<Config::world_min_y || y>Config::world_max_y)return stone;
        const auto& bands=Ridge_Ore_Heights::profiles[std::size_t(y-Config::world_min_y)];
        const oc::noise::RidgeNoise noise{seed};
        const auto content=[&](float frequency,float dx,float dy,float dz){
            return noise.noise3(float(x)*frequency+dx,float(y)*frequency+dy,float(z)*frequency+dz)*0.5f+0.5f;
        };
        const float gold=badlands?bands.badlands_gold:bands.gold;
        const bool mossy=forest && depth<90;
        // Main field is shared by iron, precious ores and mossy stone.
        // Different veins remain spatially coherent at all chunk borders.
        const bool need_core=bands.iron<2.f || gold<2.f || bands.diamond<2.f || bands.rare<2.f || mossy;
        const float core=need_core ? content(0.11f,0.f,0.f,0.f) : 0.5f;
        if(core>bands.rare)return ids[2];
        if(core>bands.diamond)return ids[3];
        // Use the opposite tail so overlapping diamond and gold bands do not
        // erase gold. It costs no extra noise sample.
        if(1.f-core>gold)return ids[4];
        if(bands.copper<2.f && content(0.13f,31.7f,-4.2f,9.9f)>bands.copper)return ids[5];
        if(bands.lapis<2.f && content(0.13f,43.1f,-12.3f,7.4f)>bands.lapis)return ids[6];
        if(bands.coal<2.f && content(0.13f,-17.3f,12.6f,5.1f)>bands.coal)return ids[7];
        if(core>bands.iron)return ids[8];
        return mossy && core>0.68855f ? ids[9] : stone;
    }
}
int main() {
    std::mt19937 random(34271);
    for(int trial=0;trial<1024;++trial){
        const int origin=int(random()%20000001u)-10000000;
        const int z=int(random()%20000001u)-10000000;
        const int y=Config::world_min_y+int(random()%Config::world_height);
        for(int world=0;world<3;++world){
            const auto seed=std::uint32_t(random());
            const int depth=int(random()%512);
            const bool badlands=world==1, forest=world==2;
            for(int offset=0;offset<32;++offset){
                const int x=origin+offset;
                const auto expected=reference(seed,x,y,z,depth,badlands,forest);
                const auto actual=Ridge_Ore_Heights::layeredMaterial(seed,x,y,z,depth,badlands,forest,ids);
                if(actual!=expected){
                    std::fprintf(stderr,"seed=%u xyz=(%d,%d,%d)\n",seed,x,y,z);
                    return 1;
                }
            }
            std::array<uint16_t,32> out{},original{};
            std::array<int,32> heights{};
            constexpr uint16_t pending=65535;
            const uint32_t badmask=random(),forestmask=random();
            for(int offset=0;offset<32;++offset){
                heights[offset]=y+int(random()%512);
                original[offset]=(random()%5)?pending:uint16_t(random()%1000);
            }
            out=original;
            Ridge_Ore_Heights::layeredRow32(seed,origin,y,z,heights.data(),badmask,forestmask,pending,ids,out.data());
            for(int offset=0;offset<32;++offset){
                const uint16_t expected=original[offset]==pending?uint16_t(reference(seed,origin+offset,y,z,heights[offset]-y,(badmask>>offset)&1,(forestmask>>offset)&1)):original[offset];
                if(out[offset]!=expected){std::fprintf(stderr,"masked row mismatch seed=%u xyz=(%d,%d,%d)\n",seed,origin+offset,y,z);return 2;}
            }
        }
    }
}
