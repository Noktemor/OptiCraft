#include "rendering/vulkan/rendering/Far_Mesh_Handoff.h"
#include <cassert>
#include <iostream>
using Chunk_Residency::Far_Horizon_Frame;
using namespace OptiCraft::Vulkan;
using Ptr=std::shared_ptr<const Far_Horizon_Frame>;
auto coarse(int x,int z,uint64_t owner=7){
 auto f=std::make_shared<Far_Horizon_Frame>();f->centerX=x;f->centerZ=z;f->coarseOwner=owner;f->coarseGeneration=1;f->coveredColumns=250000;return f;
}
Ptr refinement(Ptr base,uint32_t budget,uint32_t carry=0){
 auto f=std::make_shared<Far_Horizon_Frame>(*base);f->coarseSource=base;f->refined=true;f->requestedSamples=budget;f->carriedSamples=carry;return f;
}
int main(){
 for(int x=-192;x<=192;x+=32)for(int z=-192;z<=192;z+=32){
  Ptr old=coarse(x-32,z),base=coarse(x,z),same=coarse(x,z),wrong=coarse(x,z,9);
  auto c=refinement(base,0,16384),low=refinement(base,96000),full=refinement(base,160000),full2=refinement(base,160000),wrongFine=refinement(wrong,160000);
  assert(far_intermediate_mesh_eligible(base,full,old));
  assert(far_intermediate_mesh_eligible(c,full,old));
  assert(far_intermediate_mesh_eligible(low,full,old));
  assert(far_intermediate_mesh_eligible(c,low,old));
  assert(!far_intermediate_mesh_eligible(c,full,base));
  assert(!far_intermediate_mesh_eligible(c,full,low));
  assert(!far_intermediate_mesh_eligible(c,full2,{}));
  assert(!far_intermediate_mesh_eligible(same,full,old));
  assert(!far_intermediate_mesh_eligible(c,wrongFine,old));
  assert(!far_intermediate_mesh_eligible(full,full2,old));
  assert(!far_intermediate_mesh_eligible(full,low,old));
  assert(!far_intermediate_mesh_eligible(full,full,old));
  assert(!far_intermediate_mesh_eligible(c,base,old));
  assert(!far_intermediate_mesh_eligible(c,refinement(base,0),old));
  assert(!far_intermediate_mesh_eligible({},full,old));
 }
 std::chrono::steady_clock::time_point deadline{};
 const auto t=std::chrono::steady_clock::time_point{std::chrono::seconds(12)};
 assert(far_intermediate_mesh_grace(deadline,t));
 const auto first=deadline;
 assert(far_intermediate_mesh_grace(deadline,t+std::chrono::milliseconds(99))&&deadline==first);
 assert(!far_intermediate_mesh_grace(deadline,t+std::chrono::milliseconds(100))&&deadline==first);
 assert(!far_intermediate_mesh_grace(deadline,t+std::chrono::seconds(10))&&deadline==first);
 std::cout<<"bounded 100ms grace PASS\n";
 std::cout<<"169 windows * 15 checks: correct identity, quality, no downgrade, no first-load policy change PASS\n";
}
