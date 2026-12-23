#include "world/chunks/Orgasm_Far_Entrance_Producer.h"
#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <cstring>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 auto height=[](int x,int z){return 94+int(10*std::sin(x*.011)+8*std::cos(z*.009));};
 size_t stamps=0,columns=0,removed=0;
 for(uint32_t seed:{31337u,12095u,18031u})for(int tz=-11;tz<=11;tz+=4)for(int tx=-10;tx<=10;tx+=4){
    std::vector<Gpu_Cave_Dispatch::Stamp> all,open;
    Addressable_Caves::append(all,{tx*32,tz*32,32},seed,height);
    Addressable_Caves::append_entrances(open,{tx*32,tz*32,32},seed,height);
    size_t k=0;
    for(const auto& s:all)if(s.type==Gpu_Cave_Dispatch::Shaft){assert(k<open.size()&&memcmp(&s,&open[k],sizeof(s))==0);++k;}
    assert(k==open.size());stamps+=k;
    auto tile=build_far_entrance_tile(tx,tz,seed,63,2,height);assert(tile);
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
       int wx=tx*32+x,wz=tz*32+z,h=height(wx,wz),depth=0;
       while(depth<8&&h>71&&h<=130){
          bool carved=false;int y=h-depth;
          for(const auto& st:all)if(st.type==Gpu_Cave_Dispatch::Shaft){
             const float dx=(float(wx)+.5f-st.x)/st.rxz,dz=(float(wz)+.5f-st.z)/st.rxz,dy=(float(y)+.5f-st.y)/st.ry;
             const float dx2=dx*dx,dz2=dz*dz,dy2=dy*dy;
             if(dx2+dz2<=1.f&&dx2+dy2+dz2<=1.f){carved=true;break;}
          }
          if(!carved)break;++depth;
       }
       auto cut=tile->find(x,z);
       assert(bool(cut)==bool(depth));
       if(cut){assert(cut->top==h&&cut->floor==h-depth);removed+=depth;++columns;}
    }
 }
 assert(stamps&&columns&&removed);
 auto mat=[](int,int){return uint16_t(1);};
 auto detail=[&](int x,int z,int){return std::pair{height(x,z),mat(x,z)};};
 size_t calls=0;
 auto entrance=[&](int x,int z,std::stop_token st){++calls;return build_far_entrance_tile(x,z,31337,63,2,height,st);};
 auto base=build_far_horizon(0,0,height,mat,63,7,{},detail);
 auto old=refine_far_surface(base,0,0,detail);assert(old&&old->entranceFloor.empty());
 auto f=refine_far_surface(base,0,0,detail,{},nullptr,true,160000,nullptr,nullptr,entrance);
 assert(f&&f->entranceFreshTiles==calls&&calls<=64&&f->entranceCutPatches&&f->fineSamples.size()==old->fineSamples.size());
 size_t changed=0;for(size_t k=0;k<f->cells.size();++k){
    const auto& c=f->cells[k];const auto& prior=old->cells[k];const int n=far_voxel_subdivisions(*f,c);
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
       auto p=far_voxel_patch(*f,c,i,j),q=far_voxel_patch(*old,prior,i,j);
       assert(p.x==q.x&&p.z==q.z&&p.w==q.w&&p.d==q.d&&p.water==q.water);
       if(p.caveFloor){assert(!p.water&&p.material==2&&p.top<q.top);++changed;}
       else assert(p.top==q.top&&p.material==q.material&&p.waterDepth==q.waterDepth);
    }
 }
 assert(changed==f->entranceCutPatches);
 for(size_t i=0;i<f->fineSamples.size();++i)assert(f->fineSamples[i].height==old->fineSamples[i].height&&f->fineSamples[i].material==old->fineSamples[i].material);
 calls=0;auto repeat=refine_far_surface(base,0,0,detail,{},f,true,160000,nullptr,nullptr,entrance);
 assert(repeat&&!calls&&repeat->entranceReusedTiles==f->entranceFreshTiles&&repeat->entranceFloor==f->entranceFloor);
 calls=0;auto fast=refine_far_surface(base,0,0,detail,{},nullptr,true,96000,nullptr,nullptr,entrance);
 assert(fast&&!calls&&fast->entranceFloor.empty());
 std::cout<<"SHAFTS "<<stamps<<" exact dry columns "<<columns<<" carved voxels "<<removed<<" visual cuts "<<changed<<" reuse "<<repeat->entranceReusedTiles<<" PASS\n";
}
