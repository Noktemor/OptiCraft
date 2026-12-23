#include "rendering/vulkan/streaming/VulkanChunkStreamPlan.h"
#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#include <iostream>
using namespace OptiCraft::Vulkan;
int count=0,passed=0;
void check(bool b,const char* what){++count;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<what<<'\n';}
LiveChunkPacket packet(ChunkKey k,uint64_t inst,uint64_t version=1){LiveChunkPacket p{};p.position=k;p.chunkInstance=inst;p.blocksVersion=version;p.meshVersion=version;p.meshKinds=3;p.blockWords={0x00010001};p.metaWords={0};p.lightWords={0xffffffff};return p;}
void put(VulkanChunkStreamPlan& p,LiveChunkPacket x){std::vector<LiveChunkPacket> b;b.push_back(std::move(x));p.submit(std::move(b));}
bool publish(GpuMeshTransactions& q){uint32_t n=4,m=3;if(!q.startCount()||!q.finishCount({&n,1},{&m,1}))return false;auto c=q.verifyEmit({&n,1},{&m,1});if(!c[0].valid)return false;q.acceptPublish(c);return true;}
int main(){
 const ChunkKey key{1,2,3,4};
 for(uint64_t cpu:{8ull,100ull,200ull}){
  VulkanChunkStreamPlan p(2,4);GpuMeshTransactions q(2,4096,4096,1);
  put(p,packet(key,100));auto first=p.take(1);auto old=p.lookup(key).value();const auto snapshot=p.residentSnapshot();check(snapshot.size()==1&&snapshot[0].key==key&&snapshot[0].generation==old.generation,"bulk resident snapshot matches lookup");q.dirty(old.slot,old.generation);check(publish(q),"initial mesh published");
#ifdef OC_GEOMETRY_HANDOFF
  check(p.beginPromotionReplacement(key,100,cpu),"authorized handoff");
#else
  p.evict(key);check(true,"legacy retirement scheduled");
#endif
  auto wait=p.take(1);for(auto& e:wait.releases)q.evict(e.slot,e.generation);
  check(wait.releases.empty() && p.lookup(key).has_value(),"source stays resident before CPU packet");
  check(q.stats().nonemptyMeshes==1,"published old geometry remains available");
  put(p,packet(key,cpu,2));auto denied=p.take(1,[](uint32_t,const auto&,bool){return false;});
  check(denied.uploads.empty() && p.lookup(key).has_value() && p.pendingCount()==1,"admission refusal retains source and packet");
  auto next=p.take(1);check(next.uploads.size()==1 && next.releases.empty(),"one replacement upload, no eviction");
  if(next.uploads.empty())continue;
  const auto& u=next.uploads[0];auto now=p.lookup(key).value();
  check(!u.resetDraw && !u.newResident,"no draw reset or duplicate resident");
  check(now.generation==old.generation && now.slot==old.slot && now.instance==cpu,"stable slot and new CPU identity");
  check(u.uploadVoxels && next.remeshSlots.size()==1,"voxel upload schedules remesh even for equal IDs");
  q.dirty(now.slot,now.generation);
  check(q.stats().nonemptyMeshes==1 && q.stats().outdatedMeshes==1,"old opaque and misc ranges retained through remesh");
  uint32_t n=4,m=3,bad=2;bool counted=q.startCount()&&q.finishCount({&n,1},{&m,1});check(counted,"candidate allocated");
  if(counted){auto c=q.verifyEmit({&bad,1},{&m,1});check(!c[0].valid && q.stats().nonemptyMeshes==1,"failed emit preserves published mesh");q.acceptPublish(c);check(publish(q),"retry publishes replacement");}
  check(q.stats().readyMeshes==1 && q.stats().nonemptyMeshes==1,"one current published mesh");
  put(p,packet(key,cpu+1,3));auto ordinary=p.take(1);check(ordinary.uploads.size()==1 && ordinary.uploads[0].resetDraw && ordinary.uploads[0].generation!=now.generation,"unrelated replacement still invalidates draw identity");
 }
#ifdef OC_GEOMETRY_HANDOFF
 {VulkanChunkStreamPlan p(1,2);put(p,packet(key,100));p.take(1);check(!p.beginPromotionReplacement(key,99,8),"wrong GPU identity rejected");check(p.beginPromotionReplacement(key,100,8),"stale packet fixture armed");put(p,packet(key,7));check(p.take(1).uploads.empty() && p.lookup(key)->instance==100,"stale CPU instance cannot replace source");put(p,packet(key,8));check(p.take(1).uploads.size()==1 && p.lookup(key)->instance==8,"correct CPU instance replaces source");}
 {VulkanChunkStreamPlan p(1,2);put(p,packet(key,100));p.take(1);check(p.beginPromotionReplacement(key,100,8),"eviction fixture armed");p.retireForReplacement(key);put(p,packet(key,8));auto batch=p.take(1);check(batch.releases.size()==1 && batch.uploads.size()==1 && batch.uploads[0].resetDraw,"forced teardown cannot retain old geometry");}
 {using I=OptiCraft::Gpu_Promotion_Commit_Inbox;I inbox;auto h=inbox.submit({1,2,0,0,0,1,{1},{1}});check(!inbox.set_applying_instance(1,8),"identity cannot be published before apply");inbox.drain([&](const auto& r){check(!inbox.set_applying_instance(2,8),"wrong ticket rejected");check(inbox.set_applying_instance(r.ticket,8),"owner stores CPU instance");return I::Apply_Result::Accepted;});check(h.status()==I::Status::Accepted && h.cpu_instance()==8,"identity survives hidden arrival");check(inbox.publish_accepted(1) && h.status()==I::Status::Committed && h.cpu_instance()==8,"committed handle retains identity");}
#endif
 {
  VulkanChunkStreamPlan p(3,16);
  auto push=[&](int x,uint64_t rev,uint64_t priority,bool edit=false){
   auto next=packet({0,x,0,0},1,rev);
   next.priority=priority;next.interactive=edit;put(p,std::move(next));
  };
  push(9,1,99);p.take(1);
  push(9,2,99);push(2,1,4);push(8,1,80,true);
  const auto edit=p.take(1,{},{},true,true);
  check(edit.uploads.size()==1 && edit.uploads[0].packet.position.x==8,"interactive change bypasses ordinary streaming");
  const auto near=p.take(1,{},{},false,true);
  check(near.uploads.size()==1 && near.uploads[0].packet.position.x==2,"near new chunk precedes far resident refresh");
  push(1,1,1);push(2,2,4);
  const auto full=p.take(2,{},{},false,true);
  check(full.uploads.size()==2 && full.uploads[0].packet.position.x==2 && full.uploads[1].packet.position.x==9 &&
        p.pendingCount()==1,"full slot table admits resident refreshes and retains blocked new chunk");
  p.evict({0,8,0,0});
  const auto freed=p.take(1,{},{},false,true);
  check(freed.uploads.size()==1 && freed.uploads[0].packet.position.x==1,"pending near chunk admitted after slot release");
 }
 std::cout<<passed<<'/'<<count<<'\n';return passed!=count;
}
