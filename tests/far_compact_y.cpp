#include "rendering/vulkan/entities/FarItemQuad.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>
using namespace OptiCraft::Vulkan;
int main(){
 FarQuadStorage compact,wide;compact.enableCompact(true);
 constexpr size_t n=1000000;
 compact.reserve(n);wide.reserve(n);
 std::mt19937 rng(31337);
 for(size_t k=0;k<n;++k){
  const float x=float(int(rng()%16001)-8000),z=float(int(rng()%16001)-8000),y=float(int(rng()%512)-64),h=y+float(1+rng()%64);
  const auto face=FarItemQuad::canonical_face(k%6,8+8*(rng()%32),rng()%512);
  auto q=FarItemQuad::canonical_rect(x,x+32,z,z+16,y,h,.125f,.25f,.375f,.5f,face);
  if(k%97==0)q.y[0]=q.y[1]=std::bit_cast<float>(uint32_t(0x80000000u));
  if(k%113==0)q.y[2]=q.y[3]=std::bit_cast<float>(uint32_t(0x7fc12345u));
  assert(FarItemQuadCompact::accepts(q));auto round=FarItemQuadCompact::pack(q).expand();
  assert(!std::memcmp(&q,&round,sizeof q));
  compact.push_back(q);wide.push_back(q);
 }
 assert(compact.compact()&&!wide.compact());
 assert(compact.capacityBytes()==n*44&&wide.capacityBytes()==n*52);
 for(size_t k=0;k<n;++k){auto a=compact[k],b=wide[k];assert(!std::memcmp(&a,&b,sizeof a));}
 auto q=wide[0];q.y[0]=0.f;q.y[1]=-0.f;
 assert(!FarItemQuadCompact::accepts(q));compact.push_back(q);wide.push_back(q);
 assert(!compact.compact()&&compact.size()==n+1);
 for(size_t k=0;k<=n;++k){auto a=compact[k],b=wide[k];assert(!std::memcmp(&a,&b,sizeof a));}
 FarQuadStorage retained;retained.enableCompact(true);retained.push_back(wide[1]);assert(retained.compact());retained.release();assert(retained.compact()&&retained.empty()&&retained.capacityBytes()==0);
 std::cout<<"1000000 exact records incl signed zero and NaN; 52000000 -> 44000000 bytes; wide fallback exact PASS\n";
}
