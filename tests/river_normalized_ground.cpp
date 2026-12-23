#include "world/generation/River_Network.h"
#include <cmath>
#include <iostream>
#include <array>
#include <cstdint>
#include <cassert>
int main(){
 uint64_t hash=1469598103934665603ull;size_t count=0;
 for(int style=0;style<8;++style){
   auto height=[=](int x,int z){
      if(style==6)return ((uint32_t(x/4)+uint32_t(z/4))&3u)==0?-32768:32767;
      if(style==7)return 100;
      if(style==5)return -20+int(70*std::sin(x*.013)+35*std::cos(z*.019)); // sea-only/dry core
      if(style!=1)return 88+int(37*std::sin(x*.017)+26*std::cos(z*.023));
      return 63+int(85000*std::sin(x*.009)*std::cos(z*.007)+68000*std::sin((x+z)*.013));
   };
   River_Network old(34567+style,height,63),now(34567+style,height,63);
   for(auto* net:{&old,&now}){
    net->use_fp32_contract(true);net->use_lattice_hydrology(true);
    if(style>=2&&style<=4){
      auto row=[=](int x,int z){return double(height(x,z))+(style==3?.25:0.);};
      net->set_height_rows([=](int x,int z,int step,std::span<double> out){for(size_t i=0;i<out.size();++i)out[i]=row(x+int(i)*step,z);return true;},style==4);
      net->set_height_columns([=](int x,int z,int step,std::span<double> out){for(size_t i=0;i<out.size();++i)out[i]=row(x,z+int(i)*step);return true;},style==4);
    }
   }
   // Style 1 intentionally violates the certificate; fallback must match.
   // Style 3 provides fractional data and must stay on the reference path.
   if(style==6)now.set_integer_height_bounds(-32768,32767);
   else if(style==7)now.set_integer_height_bounds(100,100);
   else now.set_integer_height_bounds(-256,1024);
   for(auto p:{std::array{0,0},std::array{-1,-1},std::array{3,-5},std::array{-17,11}}){
    for(int tz=0;tz<8;++tz)for(int tx=0;tx<8;++tx){
       std::array<River_Network::Column,1024> a{},b{};
       old.copy_chunk_columns(p[0]*8+tx,p[1]*8+tz,a);
       now.copy_chunk_columns(p[0]*8+tx,p[1]*8+tz,b);
       for(size_t i=0;i<a.size();++i){
        const auto x=a[i],y=b[i];
        assert(x.river==y.river&&x.top==y.top&&x.water==y.water&&x.bed==y.bed&&x.fall==y.fall&&x.lake==y.lake);
        for(int n:{int(x.river),x.top,x.water,x.bed,x.fall,int(x.lake)})hash=(hash^uint32_t(n))*1099511628211ull;++count;
       }
    }
   }
 }
 std::cout<<"normalized/reference "<<count<<" columns hash "<<std::hex<<hash<<std::dec<<" PASS\n";
}
