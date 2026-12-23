#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
#include <set>
using namespace Chunk_Residency;
static int align8(int x){return x>=0?x/8*8:(x+1)/8*8-8;}
int main(){
 auto height=[](int,int){return 90;};
 auto material=[](int,int){return uint16_t(1);};
 auto detail=[&](int x,int z,int){return std::pair{height(x,z),material(x,z)};};
 const auto tree=[](int x,int z,int span)->std::optional<Far_Horizon_Tree>{
    if((uint32_t(x/4)*137u+uint32_t(z/4)*257u+9u)%7u>=3u)return {};
    return Far_Horizon_Tree{x+span/2,90,z+span/2,1,3};
 };
 auto base=build_far_horizon(-31,27,height,material,63,7,{},detail,tree);
 assert(base&&base->coveredColumns==250000);
 auto refined=refine_far_surface(base,-31,27,detail,{},nullptr,true,160000,tree);
 assert(refined&&refined->woodlandTrees&&refined->woodlandTrees<=1408&&refined->woodlandFreshQueries<=6144);
 const auto validate=[&](const Far_Horizon_Frame& f){
    size_t extras=0,logical=0;std::set<std::pair<int,int>> added;
    std::array<uint32_t,3> query{},trees{};
    for(size_t k=0;k<f.cells.size();++k){
      const auto& c=f.cells[k];const auto& b=base->cells[k];
      assert(c.treeCount>=b.treeCount);
      for(size_t i=0;i<b.treeCount;++i){
        const auto& x=base->trees[b.firstTree+i];const auto& y=f.trees[c.firstTree+i];
        assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.species==y.species&&x.variant==y.variant);
      }
      if(!c.woodlandComplete)continue;
      assert(c.treeCount==b.treeCount+c.woodlandCount&&!c.treeRefined);
      const int d=far_horizon_distance(f.detailCenterX,f.detailCenterZ,c.x,c.z,c.w,c.d);
      assert(d>=12&&d<96);
      const size_t band=d<24?0:d<48?1:2;
      query[band]+=c.woodlandQueries;trees[band]+=c.woodlandCount;logical+=c.woodlandQueries;
      for(size_t i=b.treeCount;i<c.treeCount;++i){
        const auto& t=f.trees[c.firstTree+i];const auto exact=tree(align8(t.x),align8(t.z),8);
        assert(exact&&exact->x==t.x&&exact->z==t.z&&exact->species==t.species&&exact->variant==t.variant);
        assert(t.x>=c.x*32&&t.x<(c.x+c.w)*32&&t.z>=c.z*32&&t.z<(c.z+c.d)*32);
        assert(added.emplace(t.x,t.z).second);
        for(size_t j=0;j<b.treeCount;++j){const auto& old=base->trees[b.firstTree+j];assert(align8(old.x)!=align8(t.x)||align8(old.z)!=align8(t.z));}
        ++extras;
      }
    }
    assert(extras==f.woodlandTrees&&extras<=1408&&logical<=6144);
    assert(query[0]<=3072&&query[1]<=2048&&query[2]<=1024&&trees[0]<=640&&trees[1]<=512&&trees[2]<=256);
 };
 validate(*refined);
 auto repeat=refine_far_surface(base,-31,27,detail,{},refined,true,160000,tree);
 assert(repeat&&repeat->woodlandFreshQueries==0&&repeat->woodlandTrees==refined->woodlandTrees&&repeat->woodlandReusedCells);validate(*repeat);
 auto fast=refine_far_surface(base,-24,27,detail,{},repeat,true,96000,tree);
 assert(fast&&!fast->woodlandFreshQueries);validate(*fast);
 auto coldFast=refine_far_surface(base,-31,27,detail,{},nullptr,true,96000,tree);
 assert(coldFast&&!coldFast->woodlandTrees&&!coldFast->woodlandFreshQueries);
 std::cout<<"WOODLAND base "<<base->trees.size()<<" extra "<<refined->woodlandTrees<<" fresh "<<refined->woodlandFreshQueries<<" reused cells "<<repeat->woodlandReusedCells<<" fast "<<fast->woodlandTrees<<" PASS\n";
}
