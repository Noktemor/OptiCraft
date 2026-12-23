#include "world/chunks/Orgasm_Far_Sky.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
struct R{int x,y;};
static void same(const Far_Sky_Frame& a,const Far_Sky_Frame& b){
 assert(a.samples==b.samples&&a.coarsenedTiles==b.coarsenedTiles&&a.truncated==b.truncated);
 assert(a.footprints.size()==b.footprints.size()&&a.ranges.size()==b.ranges.size());
 for(size_t i=0;i<a.footprints.size();++i){
  const auto& x=a.footprints[i];const auto& y=b.footprints[i];
  assert(x.x==y.x&&x.z==y.z&&x.w==y.w&&x.d==y.d&&x.first==y.first&&x.count==y.count);
 }
 for(size_t i=0;i<a.ranges.size();++i)assert(a.ranges[i].low==b.ranges[i].low&&a.ranges[i].high==b.ranges[i].high);
}
int main(){
 std::vector<std::array<int,2>> anchors;
 for(int z=-8000;z<=8000;z+=384)for(int x=-8000;x<=8000;x+=384)anchors.push_back({x,z});
 size_t calls=0;
 auto sample=[&](int x,int z){++calls;const int h=220+int(std::abs(int64_t(x)*7+z*11)%300);
  return std::abs(int64_t(x)*13+z*19)%5?std::array<R,3>{R{1,0},R{1,0},R{1,0}}:
      std::array<R,3>{R{h,h+7},R{h+30,h+35},R{1,0}};};
 auto previous=build_far_sky(0,0,250,anchors,sample);assert(previous&&!previous->truncated);
 size_t reused=0;
 for(auto [x,z]:{std::pair{32,0},std::pair{64,0},std::pair{-32,32},std::pair{-64,-32}}){
  calls=0;auto direct=build_far_sky(x,z,250,anchors,sample);assert(direct&&calls==direct->samples);
  calls=0;auto cached=build_far_sky(x,z,250,anchors,sample,{},previous);
  assert(cached&&calls+cached->reusedSamples==cached->samples);
  same(*direct,*cached);assert(cached->reusedSamples>0&&cached->reusedTiles>0);reused+=cached->reusedSamples;
  previous=std::move(cached);
 }
 auto empty=[](int,int){return std::array<R,1>{R{1,0}};};
 auto a=build_far_sky(0,0,250,anchors,empty);
 auto b=build_far_sky(32,0,250,anchors,empty,{},a);
 assert(b&&b->footprints.empty()&&b->reusedSamples>0);
 std::stop_source cancel;cancel.request_stop();assert(!build_far_sky(32,0,250,anchors,empty,cancel.get_token(),a));
 std::cout<<"sky "<<reused<<" exact reused columns, empty tiles + coarsening + cancellation PASS\n";
}
