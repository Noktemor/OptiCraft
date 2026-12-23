#include "rendering/vulkan/entities/FarItemQuad.h"
#include <cassert>
#include <random>
#include <chrono>
#include <iostream>
#include <bit>
#include <span>
#include <cstddef>
#include <cstring>
using namespace OptiCraft::Vulkan;
using Clock=std::chrono::steady_clock;
struct Input{float x,X,z,Z,b,t,u,v,scale,light;uint32_t dir;};
FarItemQuad legacy(Input p){
 float nx=0,ny=0,nz=0;float s=p.dir%2?-p.scale:p.scale;
 if(p.dir/2==0)nx=s;else if(p.dir/2==1)ny=s;else nz=s;
 uint32_t face=FarItemVertex::pack(nx,ny,nz,p.light);
 const float x=p.x,X=p.X,z=p.z,Z=p.Z,b=p.b,t=p.t;
 std::array<std::array<float,3>,4> of;
 switch(p.dir){
 case 0:of={{{X,b,Z},{X,b,z},{X,t,z},{X,t,Z}}};break;
 case 1:of={{{x,b,z},{x,b,Z},{x,t,Z},{x,t,z}}};break;
 case 2:of={{{x,t,Z},{X,t,Z},{X,t,z},{x,t,z}}};break;
 case 3:of={{{x,b,z},{X,b,z},{X,b,Z},{x,b,Z}}};break;
 case 4:of={{{x,b,Z},{X,b,Z},{X,t,Z},{x,t,Z}}};break;
 case 5:of={{{X,b,z},{x,b,z},{x,t,z},{X,t,z}}};break;
 default:abort();
 }
 return FarItemQuad::pack(of,p.u,p.v,p.u,p.v,face);
}
FarItemQuad canonical(Input p){
 uint32_t face=FarItemQuad::canonical_face(p.dir,uint32_t(p.scale*8.f),uint32_t(p.light));
 return FarItemQuad::canonical_rect(p.x,p.X,p.z,p.Z,p.b,p.t,p.u,p.v,p.u,p.v,face);
}

int main(){
 std::mt19937 r(31337);std::vector<Input> v;v.reserve(1000000);
 for(int i=0;i<1000000;++i){
  float x=float(int(r()%128000001)-64000000),z=float(int(r()%128000001)-64000000);
  float X=x+float(1+r()%512),Z=z+float(1+r()%512),b=float(int(r()%1290)-256)+.875f,t=b+float(r()%129);
  const uint32_t dir=r()%6;
  v.push_back({x,X,z,Z,b,t,float(r()%4096)/4096.f,float(r()%4096)/4096.f,float(8+r()%249)/8.f,float(r()%512),dir});
 }
 for(auto p:v){auto a=legacy(p),b=canonical(p);assert(!std::memcmp(&a,&b,sizeof(a)));for(int j=0;j<4;++j){auto q=a.vertex(j),w=b.vertex(j);assert(!std::memcmp(&q,&w,sizeof(q)));}}
 std::cout<<"EXACT "<<v.size()<<" rects and "<<v.size()*4<<" corners PASS\n";
 std::vector<FarItemQuad> out(v.size());
 for(int mode:{0,1,1,0,0,1,1,0}){
  auto t=Clock::now();for(size_t i=0;i<v.size();++i)out[i]=mode?canonical(v[i]):legacy(v[i]);
  auto ms=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
  uint64_t h=0;for(auto b:std::as_bytes(std::span<const FarItemQuad>(out)))h=(h^std::to_integer<uint8_t>(b))*1099511628211ull;
  std::cout<<"BENCH "<<mode<<" ms "<<ms<<" hash "<<std::hex<<h<<std::dec<<std::endl;
 }
}
