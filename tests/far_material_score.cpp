#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace Chunk_Residency;
int main(){
 std::mt19937 rng(31337);std::array<int16_t,64> h;
 std::array<uint16_t,64> m;uint64_t hash=0;
 for(int k=0;k<500000;++k){
  int n=1+rng()%8,count=n*n,sea=int(rng()%400)-200;
  uint16_t water=uint16_t(rng());
  for(int i=0;i<count;++i){h[i]=int16_t(sea+int(rng()%160));m[i]=k%3==0?33:uint16_t(rng()%7);}
  if(k%5==0)h[rng()%count]=int16_t(sea-1);
  if(k%7==0)m[rng()%count]=water;
  auto a=far_material_discordance(h.data(),m.data(),count,sea,water,false);
  auto b=far_material_discordance(h.data(),m.data(),count,sea,water,true);
  assert(a==b);hash=(hash*1099511628211ull)^a;
 }
 std::cout<<"500000 score pairs match: "<<std::hex<<hash<<" PASS\n";
}
