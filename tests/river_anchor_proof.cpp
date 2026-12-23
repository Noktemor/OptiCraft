#include "world/generation/River_Network.h"
#include "world/generation/Region_Cache.h"
#include <cassert>
#include <iostream>
#include <array>
#include <algorithm>
#include <span>
#include <atomic>
#include <thread>
static int terrain(int x,int z){
    return 100+int((uint32_t(x)*2654435761u ^ uint32_t(z)*2246822519u)>>24)%41;
}
int main(){
    Region_Cache<int> c;
    assert(!c.peek_ready(1));
    auto lease=c.get(1,1,[]{return std::make_shared<int>(123);});
    auto peek=c.peek_ready(1);assert(peek&&*peek==123);
    c.clear();assert(!c.peek_ready(1)&&*peek==123&&*lease==123);
    River_Network river(31337,terrain,63);
    river.use_fp32_contract(true);river.use_lattice_hydrology(true);
    river.set_height_rows([](int x,int z,int step,std::span<double> dst){
        for(size_t i=0;i<dst.size();++i)dst[i]=terrain(x+int(i)*step,z);return true;
    },true);
    constexpr int rx=-4,rz=-7;
    river.prewarm_region_at(rx*256,rz*256);
    auto p=river.ridge_anchor_proof(rx*256,(rz-1)*256);
    std::array<double,193> a{};
    size_t copied=0,uncopied=0;
    auto verify=[&](auto& proof){
      for(int z=0;z<193;++z){
        for(size_t x=0;x<a.size();){
          bool hit=false;auto n=proof.segment(proof.x+int(x)*4,proof.z+z*4,std::span(a).subspan(x),hit);
          assert(n>0&&n<=a.size()-x);
          if(hit){for(size_t j=0;j<n;++j)assert(a[x+j]==terrain(proof.x+int(x+j)*4,proof.z+z*4));copied+=n;}
          else uncopied+=n;
          x+=n;
        }
      }
    };
    verify(p);assert(copied>=24576&&uncopied>0&&copied+uncopied==193*193);
    river.clear_cache();auto old=copied;verify(p);assert(copied==2*old);
    auto missing=river.ridge_anchor_proof(rx*256,(rz-1)*256);old=copied;verify(missing);assert(copied==old);
    bool hit=true;assert(p.segment(p.x+1,p.z,a,hit)==a.size()&&!hit);
    auto invalid=river.ridge_anchor_proof(rx*256+1,(rz-1)*256);old=copied;verify(invalid);assert(copied==old);
    river.set_height_rows([](int x,int z,int step,std::span<double> dst){
        for(size_t i=0;i<dst.size();++i)dst[i]=terrain(x+int(i)*step,z)+0.5;return true;
    },false);
    river.prewarm_region_at(rx*256,rz*256);
    auto fractional=river.ridge_anchor_proof(rx*256,(rz-1)*256);old=copied;verify(fractional);assert(copied==old);
    std::cout<<"anchor exact reuse "<<copied/2<<" / "<<193*193<<"; lease survival, negative coordinates, fractional and missing fallback PASS\n";
}
