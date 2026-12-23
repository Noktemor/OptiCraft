#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <bit>
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
bool equal(const Far_Voxel_Patch&a,const Far_Voxel_Patch&b){
 return a.x==b.x&&a.z==b.z&&a.w==b.w&&a.d==b.d&&std::bit_cast<uint32_t>(a.top)==std::bit_cast<uint32_t>(b.top)&&
        a.material==b.material&&a.water==b.water&&a.caveFloor==b.caveFloor&&a.waterDepth==b.waterDepth;
}
int main(){
 std::mt19937 r(31337);std::array<Far_Voxel_Patch,1024> out{};
 uint64_t exact=0;
 for(int i=0;i<12000;++i){
  Far_Horizon_Frame f;f.centerX=int(r()%400)-200;f.centerZ=int(r()%400)-200;f.detailCenterX=f.centerX+24;f.detailCenterZ=f.centerZ-12;
  f.refined=i%2;f.sea=int(r()%500)-250;f.waterId=7;f.entranceMaterial=11;
  Far_Horizon_Cell c;c.x=f.centerX+int(r()%500)-250;c.z=f.centerZ+int(r()%500)-250;c.w=c.d=uint16_t(1u<<(r()%5));
  c.detailN=uint8_t(std::max<int>(far_voxel_subdivisions(f,c),1u<<(r()%6)));
  int n=c.detailN;
  c.reliefDetail=i%7==0;c.shoreDetail=i%11==0;
  for(size_t q=0;q<size_t(n)*n;++q){Far_Surface_Sample x{int16_t(int(r()%2049)-1024),uint16_t(r()%15)};
   if(n<=8){c.detailHeight[q]=x.height;c.detailMaterial[q]=x.material;}else f.fineSamples.push_back(x);
   if(n>8)f.entranceFloor.push_back(q%11==0?int16_t(int(r()%2049)-1024):INT16_MIN);
  }
  if(n>8)c.fineOffset=0;
  assert(fill_far_sampled_cell(f,c,n,std::span(out).first(n*n)));
  for(int j=0;j<n;++j)for(int k=0;k<n;++k){assert(equal(out[j*n+k],far_voxel_patch(f,c,k,j)));++exact;}
 }
 std::cout<<"DIRECT "<<exact<<" patches exact incl negative dry, water bands, cave floors, LOD flags PASS\n";
 auto d=[](int x,int z,int foot){const auto hash=uint32_t(x)*1234567u^uint32_t(z)*31337u;return std::pair{40+int(hash%71),uint16_t(hash%7+1)};};
 auto b=build_far_horizon(0,0,[](int,int){return 80;},[](int,int){return uint16_t(1);},63,7,{},d);
 auto f=refine_far_surface(b,24,0,d);assert(f);
 for(int mode:{0,1,1,0,0,1,1,0}){
  auto begin=Clock::now();uint64_t hash=0;
  for(int repeat=0;repeat<16;++repeat)for(const auto& c:f->cells){
   int n=far_voxel_subdivisions(*f,c);
   if(!mode||!fill_far_sampled_cell(*f,c,n,std::span(out).first(n*n)))
      for(int j=0;j<n;++j)for(int i=0;i<n;++i)out[j*n+i]=far_voxel_patch(*f,c,i,j);
   for(int i=0;i<n*n;++i)hash=hash*1099511628211ull+std::bit_cast<uint32_t>(out[i].top)+out[i].material;
  }
  std::cout<<"BENCH "<<mode<<" ms "<<std::chrono::duration<double,std::milli>(Clock::now()-begin).count()<<" hash "<<std::hex<<hash<<std::dec<<std::endl;
 }
}
