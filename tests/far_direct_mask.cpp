#include "world/chunks/Orgasm_Far_Section_Mask.h"
#include "world/chunks/Orgasm_Far_Empty_Mask.h"
#include "world/chunks/Far_Horizon_Distant_Mask.h"
#include <random>
#include <chrono>
#include <iostream>
#include <cassert>
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
struct Op{int x,y,z;};
struct Fixture{Far_Horizon_Window w;std::vector<Op> ops;};
Fixture make(int side,int seed){
 std::mt19937 r(seed);Fixture f;f.w.x=-777;f.w.z=321;f.w.side=side;f.w.belowExclusive=int(r()%40)-15;
 size_t cells=size_t(side)*side;f.w.bits.resize((cells+31)/32);f.w.belowBits.resize((cells+31)/32);
 for(int z=0;z<side;++z)for(int x=0;x<side;++x){if(r()%2)f.w.set(f.w.x+x,f.w.z+z);else if(r()%5==0)f.w.mark_below(f.w.x+x,f.w.z+z);}
 for(size_t i=0;i<cells/2+50;++i)f.ops.push_back({f.w.x+int(r()%(side+4))-2,int(r()%64)+Far_Section_Mask::minY-4,f.w.z+int(r()%(side+4))-2});
 return f;
}
void verify(const Fixture& f,std::vector<uint32_t>& scratch){
 auto w0=f.w,w1=f.w;
 Far_Section_Mask a(w0,true),b(w1,true,&scratch);
 assert(b.ready.empty());assert(a.enable_below(w0)==b.enable_below(w1));
 for(auto t:f.ops){assert(a.set(t.x,t.y,t.z)==b.set(t.x,t.y,t.z));assert(a.contains(t.x,t.y,t.z)==b.contains(t.x,t.y,t.z));}
 a.exclude_above_below(w0);b.exclude_above_below(w1);
 for(size_t i=0;i<size_t(w0.side)*w0.side;++i)assert(a.any_ready(i)==b.any_ready(i));
 b.finalize_encoded(w1);auto oracle=a.encode(w0);assert(oracle==scratch&&b.encode(w1)==scratch);
 std::vector<Far_Saved_Empty> e{{w0.x,2,w0.z}};
 // Test the identical encoded prefix also supports appended saved masks.
 assert(append_far_empty_mask(oracle,e,true)==append_far_empty_mask(scratch,e,true));assert(oracle==scratch);
 oracle=a.encode(w0);b.finalize_encoded(w1);scratch.resize(oracle.size());
 Far_Saved_Cut cut{w0.x+1,3,w0.z+1};cut.top.fill(12);const std::array<const Far_Saved_Cut*,1> cuts{&cut};
 assert(append_far_cut_mask(oracle,e,cuts,true)==append_far_cut_mask(scratch,e,cuts,true));assert(oracle==scratch);
}
int main(){
 std::vector<uint32_t> scratch;
 for(int side:{1,5,9,17,65,129,257})for(int seed=0;seed<10;++seed)verify(make(side,seed),scratch);
 for(int r=0;r<=128;++r){
   Far_Horizon_Window old;old.x=-900-r;old.z=150-r;old.side=2*r+1;old.bits.resize((size_t(old.side)*old.side+31)/32);
   auto next=old;fill_far_distant_columns(next,far_horizon_protected_radius);
   for(int z=-r;z<=r;++z)for(int x=-r;x<=r;++x)
     if(std::max(std::abs(x),std::abs(z))>far_horizon_protected_radius)old.set(old.x+r+x,old.z+r+z);
   assert(old.bits==next.bits);
 }
 std::cout<<"70 masks including negative coordinates, 257² columns, append + recycled capacities and 129 bulk window radii exact PASS\n";
 for(int r:{4,16,48,128}){
    Far_Horizon_Window w;w.x=-900-r;w.z=150-r;w.side=2*r+1;w.bits.resize((size_t(w.side)*w.side+31)/32);
    uint64_t check=0;const int loops=1000;
    for(int m:{0,1,1,0}){
      auto start=Clock::now();
      for(int i=0;i<loops;++i){
        auto a=w;
        if(m)fill_far_distant_columns(a,far_horizon_protected_radius);
        else for(int z=-r;z<=r;++z)for(int x=-r;x<=r;++x)
          if(std::max(std::abs(x),std::abs(z))>far_horizon_protected_radius)a.set(a.x+r+x,a.z+r+z);
        check+=a.bits[i%a.bits.size()];
      }
      std::cout<<"BULK "<<r<<" "<<m<<" us "<<std::chrono::duration<double,std::micro>(Clock::now()-start).count()/loops<<" check "<<check<<"\n";
    }
 }
 for(int side:{9,65,257}){
   auto f=make(side,31337);uint64_t check=0;
   const int loops=side==257?100:side==65?400:4000;
   for(int m:{0,1,1,0,0,1,1,0}){
    auto start=Clock::now();
    for(int j=0;j<loops;++j){
     auto w=f.w;Far_Section_Mask s(w,true,m?&scratch:nullptr);s.enable_below(w);
     for(auto t:f.ops)s.set(t.x,t.y,t.z);
     s.exclude_above_below(w);
     if(m){s.finalize_encoded(w);check+=scratch[j%scratch.size()];}
     else {auto words=s.encode(w);check+=words[j%words.size()];}
    }
    std::cout<<"BENCH "<<side<<" "<<m<<" us "<<std::chrono::duration<double,std::micro>(Clock::now()-start).count()/loops<<" check "<<check<<"\n";
   }
 }
}
