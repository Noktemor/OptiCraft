#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
static void same(const Far_Horizon_Frame& a,const Far_Horizon_Frame& b){
 assert(a.centerX==b.centerX&&a.centerZ==b.centerZ&&a.coveredColumns==250000&&b.coveredColumns==250000);
 assert(a.cells.size()==b.cells.size()&&a.trees.size()==b.trees.size());
 for(size_t k=0;k<a.cells.size();++k){
  const auto& x=a.cells[k];const auto& y=b.cells[k];
  assert(x.x==y.x&&x.z==y.z&&x.w==y.w&&x.d==y.d&&x.top==y.top&&x.terrain==y.terrain&&x.water==y.water&&x.material==y.material);
  assert(x.detailN==y.detailN&&x.detailMaterial==y.detailMaterial&&x.detailHeight==y.detailHeight&&x.firstTree==y.firstTree&&x.treeCount==y.treeCount);
 }
 for(size_t i=0;i<a.trees.size();++i){
  const auto& x=a.trees[i];const auto& y=b.trees[i];
  assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.species==y.species&&x.variant==y.variant);
 }
}
int main(){
 size_t heights=0,detailCount=0;int density=1;
 auto height=[&](int x,int z){++heights;return 67+(x/31+z/47)%41;};
 auto mat=[](int x,int z){return uint16_t(3+(std::abs(x/11+z/19)%6));};
 auto build=[&](int cx,int cz,std::shared_ptr<const Far_Horizon_Frame> previous,uint64_t id,bool hydro,bool rep=true,uint64_t generation=1){
  auto detail=[&](int x,int z,int footprint){++detailCount;const bool water=hydro&&std::max(std::abs(int64_t(x)-int64_t(cx)*32),std::abs(int64_t(z)-int64_t(cz)*32))<512;
    return std::pair{height(x,z)+(water?7:0),uint16_t(mat(x,z)+(water?20:0)+footprint%3)};};
  auto tree=[&](int x,int z,int step)->std::optional<Far_Horizon_Tree>{
   if(density==0||(density==1&&(std::abs(int64_t(x)+z)+step)%3))return {};return Far_Horizon_Tree{x,66,z,2,uint8_t(step%3)};};
  return build_far_horizon(cx,cz,height,mat,63,9,{},detail,tree,nullptr,nullptr,rep,{previous,id,generation,hydro,true});
 };
 auto previous=build(0,0,{},77,true);
 size_t total=0,queriesAvoided=0,reusedCells=0;
 for(auto [x,z]:{std::pair{32,0},std::pair{-32,0},std::pair{32,-32},std::pair{-64,32},std::pair{16,16}}){
   auto direct=build(x,z,{},77,true);
   auto cached=build(x,z,previous,77,true);
   same(*direct,*cached);
   assert(cached->coarseReusedCells&&cached->coarseReusedSamples);
   total+=cached->coarseReusedSamples;assert(cached->baseTreeQueries<=direct->baseTreeQueries);queriesAvoided+=direct->baseTreeQueries-cached->baseTreeQueries;reusedCells+=cached->baseTreeReusedCells;
   previous=std::move(cached);
 }
 auto different=build(32,0,previous,78,true);assert(!different->coarseReusedCells);
 auto newGeneration=build(32,0,previous,77,true,true,2);assert(!newGeneration->coarseReusedCells);
 auto refined=refine_far_surface(previous,previous->centerX,previous->centerZ,[&](int x,int z,int footprint){return std::pair{height(x,z)+13,mat(x,z)};},{},{},true,160000);
 assert(refined&&refined->coarseSource==previous);
 auto fromRefined=build(32,0,refined,77,true);
 auto reference=build(32,0,{},77,true);same(*fromRefined,*reference);assert(fromRefined->coarseReusedCells);
 auto differentHydro=build(32,0,previous,77,false);assert(!differentHydro->coarseReusedCells);
 auto differentRep=build(32,0,previous,77,true,false);assert(!differentRep->coarseReusedCells);
 for(int mode:{0,2}){
  density=mode;auto prev=build(0,0,{},80+mode,true);
  auto next=build(32,0,prev,80+mode,true);
  auto direct=build(32,0,{},80+mode,true);same(*next,*direct);
  assert(next->baseTreeQueries<=direct->baseTreeQueries);
  if(mode==0){assert(next->trees.empty()&&next->baseTreeReusedCells>0&&next->baseTreeReusedTrees==0);}
  else assert(next->trees.size()==5120);
  queriesAvoided+=direct->baseTreeQueries-next->baseTreeQueries;reusedCells+=next->baseTreeReusedCells;
 }
 assert(queriesAvoided&&reusedCells);
 std::cout<<"tree queries avoided "<<queriesAvoided<<" exact reuse cells "<<reusedCells<<" empty+budget capped PASS\n";
 std::cout<<"reused "<<total<<" exact coarse centers; geometry trees owner hydro representative PASS\n";
}
