#include "world/chunks/Orgasm_Far_Voxel.h"
#include <iostream>
using namespace Chunk_Residency;
int main(){
 size_t oldCalls=0,newCalls=0,detailCalls=0,totalPatches=0;
 auto height=[](int x,int z){return 40+int((uint32_t(x)*0x8d26b1u^uint32_t(z)*0x123abcdu)%120);};
 auto material=[](int x,int z){return uint16_t(1+((uint32_t(x)*197u+uint32_t(z)*53u)%13));};
 auto detail=[&](int x,int z,int){++detailCalls;return std::pair{height(x,z),material(x,z)};};
 for(auto [cx,cz]:{std::pair{0,0},std::pair{-17,-79},std::pair{211,-301}}){
  auto old=build_far_horizon(cx,cz,height,[&](int x,int z){++oldCalls;return material(x,z);},63,7,{},detail,nullptr,nullptr,nullptr,false);
  auto fresh=build_far_horizon(cx,cz,height,[&](int x,int z){++newCalls;return material(x,z);},63,7,{},detail,nullptr,nullptr,nullptr,true);
  if(!old||!fresh||old->coveredColumns!=250000||fresh->coveredColumns!=250000||old->cells.size()!=fresh->cells.size())return 1;
  for(size_t i=0;i<old->cells.size();++i){
   auto& a=old->cells[i];auto& b=fresh->cells[i];
   if(a.x!=b.x||a.z!=b.z||a.w!=b.w||a.d!=b.d||a.top!=b.top||a.terrain!=b.terrain||a.water!=b.water||a.detailN!=b.detailN||
      a.detailHeight!=b.detailHeight||a.detailMaterial!=b.detailMaterial||((!a.detailN||a.water)&&a.material!=b.material))return 2;
  }
  Far_Voxel_Patch_Cache a,b;a.build(*old);b.build(*fresh);
  if(a.patches.size()!=b.patches.size())return 3;totalPatches+=a.patches.size();
  for(size_t i=0;i<a.patches.size();++i){
   auto& x=a.patches[i];auto& y=b.patches[i];
   if(x.x!=y.x||x.z!=y.z||x.w!=y.w||x.d!=y.d||x.top!=y.top||x.material!=y.material||x.water!=y.water)return 4;
  }
  // No sampled detail: caller can request optimization but fallback center
  // material must remain the independent sample.
  size_t plainOld=0,plainNew=0;
  auto plainA=build_far_horizon(cx,cz,height,[&](int x,int z){++plainOld;return material(x,z);},63,7);
  auto plainB=build_far_horizon(cx,cz,height,[&](int x,int z){++plainNew;return material(x,z);},63,7,{},nullptr,nullptr,nullptr,nullptr,true);
  if(plainOld!=plainNew||!plainA||!plainB)return 5;
  for(size_t i=0;i<plainA->cells.size();++i)if(plainA->cells[i].material!=plainB->cells[i].material)return 6;
 }
 if(newCalls>=oldCalls)return 7;
 std::cout<<"exact patches "<<totalPatches<<" independent center material calls "<<oldCalls<<" -> "<<newCalls<<" detail calls "<<detailCalls<<" legacy exact\n";
}
