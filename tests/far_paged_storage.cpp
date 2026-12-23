#include "rendering/vulkan/entities/FarItemQuad.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>
using namespace OptiCraft::Vulkan;
int main(){
 FarQuadStorage paged,linear;linear.enableCompact(true,false);paged.enableCompact(true,true);
 constexpr size_t n=443862;constexpr size_t estimate=266627;
 paged.reserve(estimate);linear.reserve(estimate);std::mt19937 rng(31337);
 for(size_t i=0;i<n;++i){
  float x=int(rng()%16000)-8000,z=int(rng()%16000)-8000,y=int(rng()%512)-64;
  auto q=FarItemQuad::canonical_rect(x,x+32,z,z+32,y,y+32,.125,.25,.375,.5,FarItemQuad::canonical_face(i%6,8,rng()%512));paged.push_back(q);linear.push_back(q);
 }
 assert(paged.paged()&&paged.compact()&&linear.compact()&&!linear.paged());size_t seen=0;
 for(size_t i=0;i<paged.pageCount();++i){auto p=paged.page(i);assert(!memcmp(p.data(),linear.small().data()+seen,p.size_bytes()));seen+=p.size();}
 assert(seen==n&&paged.capacityBytes()<linear.capacityBytes());
 for(size_t i=0;i<n;++i){auto a=paged[i],b=linear[i];assert(!memcmp(&a,&b,sizeof a));}
 std::cout<<"actual records "<<n<<" capacity "<<linear.capacityBytes()<<" -> "<<paged.capacityBytes()<<" pages "<<paged.pageCount()<<"\n";
 auto moved=std::move(paged);assert(moved.size()==n&&paged.empty());auto q=linear[0];q.y[0]=0.f;q.y[1]=-0.f;moved.push_back(q);linear.push_back(q);
 assert(!moved.compact()&&!moved.paged()&&moved.size()==n+1);
 for(size_t i=0;i<=n;++i){auto a=moved[i],b=linear[i];assert(!memcmp(&a,&b,sizeof a));}
 FarQuadStorage rebind;rebind.enableCompact(true,true);rebind.push_back(FarItemQuad::canonical_rect(0,1,0,1,1,1,0,0,1,1,FarItemQuad::canonical_face(2,8,0)));rebind.release();
 assert(rebind.compact()&&rebind.paged()&&rebind.empty()&&rebind.capacityBytes()==0);
 std::cout<<"all pages, fallback, move, release PASS\n";
}
