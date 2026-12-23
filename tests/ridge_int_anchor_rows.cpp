#include "world/generation/Climate_FP32.h"
#include "world/generation/Ridge_Height_Prefetch.h"
#include <cassert>
#include <random>
#include <array>
#include <iostream>
#include <chrono>
#include <memory>
using Clock=std::chrono::steady_clock;
int main(){
 std::mt19937 r(31337);auto t=std::make_unique<Gpu_Climate_Tables>();for(auto& v:t->permutation)v=r()%2048;
 auto k=std::make_unique<Worldgen_FP32::Climate>(*t);std::array<double,193> d{};std::array<int32_t,193> a{};
 assert(!k->ridgeHeightRowInt(0,0,4,-256,1024,a));
 k->useRidgeNoise(true);uint64_t n=0,h=1469598103934665603ull;
 for(int i=0;i<6000;++i){
  int x=int(r()%20000001)-10000000,z=int(r()%20000001)-10000000,step=i%2?4:1;size_t size=i%3==0?193:i%3==1?64:7;
  auto dd=std::span(d).first(size);auto aa=std::span(a).first(size);
  bool old=k->ridgeHeightRow(x,z,step,-256,1024,dd),now=k->ridgeHeightRowInt(x,z,step,-256,1024,aa);
  assert(old==now);
  if(!old){std::cout<<"SKIP AVX unsupported\n";return 0;}
  for(size_t j=0;j<size;++j){assert(dd[j]==aa[j]);h=(h^uint32_t(aa[j]))*1099511628211ull;++n;}
 }
 std::cout<<"EXACT "<<n<<" signed terrain heights hash "<<std::hex<<h<<std::dec<<" PASS\n";
 for(int mode:{0,1,1,0,0,1,1,0}){
  std::array<int32_t,64*16> tile{};std::array<double,64> row{};uint64_t h2=0;auto start=Clock::now();
  for(int i=0;i<100;++i)for(int z=0;z<16;++z){
   int x=(i-50)*256,zz=(i%7-3)*256+z*4;
   if(mode)k->ridgeHeightRowInt(x,zz,4,-256,1024,std::span(tile).subspan(z*64,64));
   else {k->ridgeHeightRow(x,zz,4,-256,1024,row);for(int j=0;j<64;++j)tile[z*64+j]=int32_t(row[j]);}
   for(auto v:std::span(tile).subspan(z*64,64))h2=(h2^uint32_t(v))*1099511628211ull;
  }
  std::cout<<"BENCH "<<mode<<" ms "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" hash "<<std::hex<<h2<<std::dec<<std::endl;
 }
 using namespace Worldgen_Ridge;
 Height_Prefetch box(7,{},-256,1024);box.attach();assert(box.offerRegion(0,0));auto request=box.takeGpu();assert(request);
 Height_Result result{*request,std::vector<int32_t>(193*193)};
 for(int z=0;z<193;++z)for(int x=0;x<193;++x)result.heights[z*193+x]=(x+3*z)%1024-256;
 assert(box.submitGpu(result));std::array<int32_t,1024> block{};block.fill(-9999);
 assert(!box.copyRect(-256,-256,4,64,16,block)&&block[0]==-9999);
 auto verify=box.takeVerify();assert(verify);box.finishVerify(std::move(*verify),true);
 assert(box.copyRect(-256,-256,4,64,16,block));
 for(int z=0;z<16;++z)for(int x=0;x<64;++x)assert(block[z*64+x]==(x+3*z)%1024-256);
 std::array<int32_t,193> col{};assert(box.copyRect(512,-256,4,1,193,col));
 for(int z=0;z<193;++z)assert(col[z]==(192+3*z)%1024-256);
 std::array<int32_t,64> ir{};std::array<double,64> dr{};
 assert(box.copyRowInt(-256,-256,4,ir)&&box.copyRow(-256,-256,4,dr));
 for(int i=0;i<64;++i)assert(ir[i]==dr[i]);
 assert(!box.copyRect(513,-256,4,1,193,col)&&!box.copyRect(512,-256,4,2,193,col));
 box.detach();assert(box.copyRect(-256,-256,4,64,16,block));
 std::cout<<"GPU proof rectangle unverified exclusion, full bounds, int/FP64 row identical, retained detach lease PASS\n";
}
