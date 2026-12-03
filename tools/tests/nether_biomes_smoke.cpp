// Isolated scalar counterpart of the canonical FP32 dimension kernel.
// No Vulkan device required; tests seed-sensitive regions & palette decisions.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
using uint=uint32_t;
using std::min;using std::max;
static uint floatBitsToUint(float f){return std::bit_cast<uint>(f);}
static float uintBitsToFloat(uint u){return std::bit_cast<float>(u);}
struct vec3 {float x,y,z;};
class Harness {
 float dimensionNoise2(int,float,float) {return 0.0f;}
 float dimensionNoise3(int,vec3){return 0.13f;}
public:
#define precise
#define WG_DIM_IDS const std::array<uint,20>& ids
#include "world/generation/shared/Dimension_FP32.inl"
#undef WG_DIM_IDS
#undef precise
};
int main(){
 Harness gen;
 std::array<uint,20> ids{};
 for(uint i=0;i<ids.size();++i)ids[i]=100u+i;
 int total=0;
 for(uint seed : {0u,1u,123u,0x12345678u,0xffffffffu}){
  std::array<int,5> counts{};
  for(int z=-2048;z<=2048;z+=31)
   for(int x=-2048;x<=2048;x+=31){
    const int biome=gen.dimensionNetherBiome(x,z,seed);
    assert(biome>=0&&biome<5);
    assert(biome==gen.dimensionNetherBiome(x,z,seed));
    ++counts[size_t(biome)];++total;
    // Synthetic density=0.13: verify exact ecology surface palette.
    if(x<-32||x>32||z<-32||z>32){
     const uint b=gen.dimensionNetherBlock(x,92,z,seed,ids);
     if(biome==0)assert(b==ids[1]);
     if(biome==1)assert(b==ids[7]);
     if(biome==2)assert(b==ids[8]);
     if(biome==3)assert(b==ids[9]||b==ids[10]);
     if(biome==4)assert(b==ids[11]||b==ids[12]);
    }
   }
  for(auto count:counts)assert(count>100);
  assert(gen.dimensionNetherBlock(0,0,0,seed,ids)==ids[0]);
  assert(gen.dimensionNetherBlock(0,512,0,seed,ids)==ids[0]);
  assert(gen.dimensionNetherBlock(0,60,0,seed,ids)==0u);
  assert(gen.dimensionNetherBlock(0,59,0,seed,ids)==ids[2]);
  assert(gen.dimensionNetherBlock(1,59,1,seed,ids)==ids[1]);
 }
 // Rare ore sites must be present, and deterministic for positive/negative space.
 int quartz=0,alloy=0;
 for(int z=-300;z<=300;z+=4)
  for(int x=-300;x<=300;x+=4){
    const auto o=gen.dimensionNetherOre(x,90,z,71);
    quartz+=(o==13u);alloy+=(o==19u);
  }
 assert(quartz>20&&alloy>5);
 std::cout<<"Nether biome palette: PASS "<<total<<" samples, all five biomes, 5 seeds, stable ores="<<quartz<<"/"<<alloy<<"\n";
}
