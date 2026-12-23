#include "world/generation/River_Network.h"
#include <cassert>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <cstdint>
static int terrain(int x,int z){return 93+int(34*std::sin(x*.019)+25*std::cos(z*.021));}
static uint64_t probe(River_Network& net){
 uint64_t h=1469598103934665603ull;
 for(int z=0;z<8;++z)for(int x=0;x<8;++x){
   std::array<River_Network::Column,1024> c{};net.copy_chunk_columns(x,z,c);
   for(const auto& a:c)for(int n:{int(a.river),a.top,a.water,a.bed,a.fall,int(a.lake)})h=(h^uint32_t(n))*1099511628211ull;
 }
 return h;
}
int main(){
 uint64_t reference=0;uint64_t fractional=0;
 for(int k=0;k<11;++k){
  int mode=k%3;
  {
   River_Network net(31337,terrain,63);net.use_fp32_contract(true);net.use_lattice_hydrology(true);
   if(mode==1)net.set_integer_height_bounds(-256,1024);
   if(mode==2)net.set_height_rows([](int x,int z,int step,std::span<double> out){for(size_t i=0;i<out.size();++i)out[i]=terrain(x+int(i)*step,z)+.25;return true;},false);
   auto h=probe(net);
   if(mode!=2){if(reference)assert(reference==h);reference=h;}
   else{if(fractional)assert(fractional==h);fractional=h;}
   std::cout<<"MODE "<<mode<<" hash "<<std::hex<<h<<std::dec<<'\n';
  }
 }
 River_Network nested(31337,terrain,63);nested.use_fp32_contract(true);nested.use_lattice_hydrology(true);
 nested.set_integer_height_bounds(-256,1024);
 bool triggered=false;
 River_Network outer(31337,[&](int x,int z){
   if(!triggered&&x<=-128&&z<=-128){triggered=true;auto v=nested.column_at(2500,-2500);assert(v.top==nested.column_at(2500,-2500).top);}
   return terrain(x,z);
 },63);
 outer.use_fp32_contract(true);outer.use_lattice_hydrology(true);
 assert(probe(outer)==reference&&triggered);
 std::cout<<"NESTED "<<triggered<<" exact "<<std::hex<<reference<<std::dec<<" PASS\n";
}
