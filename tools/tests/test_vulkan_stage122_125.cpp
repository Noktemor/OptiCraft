#include "rendering/vulkan/worldgen/GpuColumnMaterialPlan.h"
#include <cassert>
#include <iostream>
using P=OptiCraft::Vulkan::GpuColumnMaterialPlan;
using I=P::Input;
int main(){
 P::Limits l{true,65535,65535,65535,1024,1024,8,8,128,128*1024*1024,256};
 std::array<int32_t,9> ys{4,-5,0,1,-1,2,-2,3,-3};
 std::array<uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
 std::array<Gpu_Cave_Dispatch::BatchColumn,3> batch{{{0,0,63,0,0},{-32,-256,63,0,0},{32,0,63,0,0}}};
 P p;
 auto make=[&](P::Limits limits,std::span<const int32_t> levels={},std::optional<I::Region> region=I::Region{-1,-1},bool cave=true){
   return P::make(-1,-8,levels.empty()?std::span<const int32_t>(ys):levels,63,4,5,true,-256,1024,ids,32,region,
      cave?std::span<const Gpu_Cave_Dispatch::BatchColumn>(batch):std::span<const Gpu_Cave_Dispatch::BatchColumn>{},limits,p);
 };
 assert(make(l));assert(p.stepCount==4&&p.cave.column==1&&p.cave.columns==3&&p.river.offset_x==224&&p.river.offset_z==0);
 assert(p.init.flags==3&&p.init.water_floor==(5u<<16|4u));
 for(unsigned i=0;i<9;++i)assert(p.init.ys[i]==ys[i]);
 assert(p.steps[0].x==16&&p.steps[1].x==16&&p.steps[2].x==32&&p.steps[2].y==9&&p.steps[3].x==4608);
 assert(p.steps[3].bindings[5].resource==P::Resource::InputWords&&p.steps[3].bindingCount==7);
 assert(p.bytes[size_t(P::Resource::InputWords)]==22539*4&&p.certificateOffset==9*65536&&p.certificateBytes==36);
 assert(p.certificateOffset+p.certificateBytes==p.bytes[size_t(P::Resource::Output)]);
 for(unsigned i=0;i<p.stepCount;++i){auto& s=p.steps[i];assert(s.barrierAfter);for(unsigned j=0;j<s.bindingCount;++j)assert(p.bytes[size_t(s.bindings[j].resource)]);}
 for(int k=0;k<10;++k){auto bad=l;switch(k){case 0:bad.fp32=false;break;case 1:bad.groupsX=4607;break;case 2:bad.groupsY=8;break;case 3:bad.localX=63;break;case 4:bad.invocations=63;break;case 5:bad.perStageStorage=6;break;case 6:bad.setStorage=6;break;case 7:bad.pushBytes=63;break;case 8:bad.storageRange=1024;break;case 9:bad.offsetAlignment=0;break;}assert(!make(bad)&&p.stepCount==4);}
 assert(!make(l,{},I::Region{0,0}));batch[1].sea=62;assert(!make(l));batch[1].sea=63;
 batch[2]=batch[1];assert(!make(l));batch[2]={32,0,63,0,0};
 auto dup=ys;dup[8]=dup[0];assert(!make(l,dup));dup=ys;dup[8]=INT32_MIN;assert(!make(l,dup));
 auto b=p.bytes[size_t(P::Resource::InputWords)];assert(P::validSlice({256,b,256+b},b,l));assert(!P::validSlice({4,b,4+b},b,l));assert(!P::validSlice({256,b,255+b},b,l));assert(!P::validSlice({UINT64_MAX-255,b,UINT64_MAX},b,l));assert(!P::validSlice({0,b+4,b+4},b,l));
 assert(make(l,std::span<const int32_t>(ys).first(1),std::nullopt,false));assert(p.stepCount==2&&p.init.ys[1]==0&&p.steps[1].x==512&&p.bytes[size_t(P::Resource::CaveKinds)]==0);
 assert(P::makePrepared(-1,-8,ys,-256,1024,ids,32,l,p));
 assert(p.stepCount==1&&p.steps[0].pass==P::Pass::Base&&p.steps[0].x==4608);
 assert(p.bytes[size_t(P::Resource::Layers)]==0&&p.bytes[size_t(P::Resource::InputWords)]==22539*4);
 assert(p.certificateOffset==9*65536&&p.certificateBytes==36);
 assert(!P::makePrepared(-1,-8,dup,-256,1024,ids,32,l,p));
 std::cout<<"Stage122/125 host ABI, limit/coordinate/duplicate rejection, descriptor ranges and optional passes PASS\n";
}
