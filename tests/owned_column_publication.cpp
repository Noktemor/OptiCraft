#include "rendering/vulkan/streaming/OwnedColumnProducer.h"
#include <iostream>
#include <chrono>
#include <thread>
using namespace OptiCraft::Vulkan;
int main(){
 int n=0;
 auto check=[&](bool b,const char*s){if(!b){std::cerr<<"FAIL "<<s<<'\n';std::exit(1);}++n;std::cout<<"PASS "<<s<<'\n';};
 using Poll=OwnedColumnProducer::Poll;
 for(int mode=0;mode<3;++mode){
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  Chunk_Manager::Gpu_Generation_Request req{{12,3,-1},Dimension_Id::Terra,1,1};m.grant(req);
  Gpu_Owned_Column_Batch batch;batch.cpuPreparedRegion=true;batch.x=12;batch.z=-1;batch.ys={3};batch.region.data={1};batch.overlays.resize(1);
  stream.accept=mode!=1;stream.throws=mode==2;
  check(producer.start(std::move(batch),std::span(&req,1)),"start column");
  std::optional<ClaimedGpuChunk> out;std::array<uint32_t,32> top{};std::weak_ptr<OverlaySnapshot> witness;
  check(producer.poll(out,&top,&witness)==Poll::Pending,"base dispatches overlay");
  bool thrown=false;Poll result=Poll::Pending;
  try{result=producer.poll(out,&top,&witness);}catch(...){thrown=true;}
#ifdef OC_PUBLICATION_NEW
  check(result==Poll::Pending&&!thrown&&stream.submissions==0&&m.directBinds==0&&!m.claims.at(1).bound,"GPU result waits for owner grant");
  check(!backend.lastSnapshot.expired(),"snapshot pinned across owner update");
  check(producer.poll(out,&top,&witness)==Poll::Pending&&stream.submissions==0,"no submit before owner update");
  m.update();check(m.ownerBinds==1&&m.claims.at(1).bound,"real owner drain binds exact claim");
  try{
   result=producer.poll(out,&top,&witness);
   auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
   while((result==Poll::Pending||result==Poll::Backpressure)&&std::chrono::steady_clock::now()<deadline){m.update();std::this_thread::yield();result=producer.poll(out,&top,&witness);}
  }catch(...){thrown=true;}
#else
  check(m.directBinds==1,"baseline binds on producer thread");
#endif
  m.update();
  if(mode==0){check(result==Poll::Published&&out&&m.claims.at(1).bound,"successful published token");check(stream.captured.position.x==12&&stream.captured.position.y==3&&stream.captured.position.z==-1&&stream.captured.chunkInstance==1&&stream.captured.meshKinds==7&&stream.captured.lightWords==std::vector<uint32_t>{0xf0f0f0f0u}&&!witness.expired()&&top[0]==0xffffffffu,"packet, witness and preview preserved");}
  if(mode==1)check(result==Poll::Rejected&&!out&&!m.claims.contains(1),"GPU refusal releases CPU exclusion");
  if(mode==2)check(thrown&&!out&&!m.claims.contains(1),"GPU throw releases CPU exclusion");
 }
#ifdef OC_PUBLICATION_NEW
 for(bool afterGrant:{false,true}){
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  Chunk_Manager::Gpu_Generation_Request req{{12,3,-1},Dimension_Id::Terra,2,1};m.grant(req);
  Gpu_Owned_Column_Batch batch;batch.cpuPreparedRegion=true;batch.x=12;batch.z=-1;batch.ys={3};batch.region.data={1};batch.overlays.resize(1);
  producer.start(std::move(batch),std::span(&req,1));std::optional<ClaimedGpuChunk> out;producer.poll(out);producer.poll(out);if(afterGrant)m.update();producer.cancel();m.update();check(!m.claims.contains(2)&&stream.submissions==0&&backend.lastSnapshot.expired(),afterGrant?"cancel granted column":"cancel pending column");
  check(producer.poll(out,nullptr,nullptr,false)==Poll::Finished && !producer.busy(),"canceled column finishes without a work grant");
 }
#endif
 {
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  Chunk_Manager::Gpu_Generation_Request req{{12,3,-1},Dimension_Id::Terra,3,1};m.grant(req);
  Gpu_Owned_Column_Batch batch;batch.cpuPreparedRegion=false;batch.x=12;batch.z=-1;batch.ys={3};batch.region.data={1};batch.overlays.resize(1);
  check(!producer.start(std::move(batch),std::span(&req,1)),"autonomous input refused in gameplay");
  m.update();check(!m.claims.contains(3)&&stream.submissions==0,"autonomous rejection releases claim");
 }
#ifdef OC_RECOVERY_NEW
 for(int mode=0;mode<4;++mode){
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  Chunk_Manager::Gpu_Generation_Request req{{12,3,-1},Dimension_Id::Terra,8,1};m.grant(req);
  Gpu_Owned_Column_Batch batch;batch.cpuPreparedRegion=true;batch.x=12;batch.z=-1;batch.ys={3};batch.region.data={1};batch.overlays.resize(1);
  m.region->allow=false;m.region->success=mode!=1;
  check(producer.start(std::move(batch),std::span(&req,1)),"recovery start");
  std::optional<ClaimedGpuChunk> out;
  auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
  while(!m.region->entered&&std::chrono::steady_clock::now()<deadline){producer.poll(out);m.update();std::this_thread::yield();}
  check(m.region->entered&&m.claims.at(8).bound&&stream.submissions==0,"blocked durable write pins claim without GPU publication");
  if(mode==2){producer.cancel();m.update();check(m.claims.contains(8)&&producer.poll(out)==Poll::Pending,"cancel does not release active writer claim");}
  m.region->allow=true;
  if(mode==3){producer.cancelAndWait();m.update();check(m.region->written&&!m.claims.contains(8)&&stream.submissions==0,"detach settles writer before release");continue;}
  Poll result=Poll::Pending;
  while((result==Poll::Pending||result==Poll::Backpressure)&&std::chrono::steady_clock::now()<deadline){result=producer.poll(out);m.update();std::this_thread::yield();}
  if(mode==0){check(result==Poll::Published&&m.region->written&&stream.submissions==1&&out,"durable result permits GPU admission");
#ifdef OC_READBACK_NEW
  check(out->recoverySnapshotDurable(),"exact durable receipt travels with published owner");
#endif
  check(m.region->key.x==12&&m.region->key.y==3&&m.region->key.z==-1&&m.region->block==0x12345678&&m.region->meta==0xAABBCCDD,"exact snapshot and coordinates written");}
  if(mode==1)check(result==Poll::Failed&&!m.region->written&&!m.claims.contains(8)&&stream.submissions==0,"disk failure prevents publication");
  if(mode==2)check(result==Poll::Rejected&&m.region->written&&!m.claims.contains(8)&&stream.submissions==0,"cancelled writer settles before rollback");
 }
#endif
#ifdef OC_BATCH_NEW
 for(int mode=0;mode<5;++mode){
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  std::array<Chunk_Manager::Gpu_Generation_Request,2> req{{{{12,3,-1},Dimension_Id::Terra,11,1},{{12,4,-1},Dimension_Id::Terra,12,1}}};
  for(auto r:req)m.grant(r);
  Gpu_Owned_Column_Batch batch;batch.cpuPreparedRegion=true;batch.x=12;batch.z=-1;batch.ys={3,4};batch.region.data={1,1};batch.overlays.resize(2);batch.overlays[1].level=1;
  m.region->allow=false;m.region->success=mode!=1;
  check(producer.start(std::move(batch),req),"two-level column starts");
  std::optional<ClaimedGpuChunk> out;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
  // For pause mode, collect one level and then remove the GPU work grant.
  if(mode==3){for(int i=0;i<4;++i){producer.poll(out);m.update();}}
  while(!m.region->entered&&std::chrono::steady_clock::now()<deadline){producer.poll(out,nullptr,nullptr,mode!=3);m.update();std::this_thread::yield();}
  check(m.region->entered && m.region->lastCount==(mode==3?1:2) && stream.submissions==0,"bounded batch starts before any GPU publication");
  if(mode==2){producer.cancel(11);m.update();check(m.claims.contains(11)&&m.claims.contains(12),"partial cancellation pins both grants during write");}
  m.region->allow=true;
  if(mode==4){check(producer.flushRecoveryWrite() && stream.submissions==0,"checkpoint settles batch without publishing");}
  unsigned published=0;bool failed=false;
  while(producer.busy()&&std::chrono::steady_clock::now()<deadline){auto result=producer.poll(out);m.update();if(out){
#ifdef OC_READBACK_NEW
  check(out->recoverySnapshotDurable(),"batch publication carries its own receipt");
#endif
  ++published;out.reset();}if(result==Poll::Failed){failed=true;break;}std::this_thread::yield();}
  if(mode==1)check(failed&&published==0&&!m.claims.contains(11)&&!m.claims.contains(12),"failed batch denies both publications");
  else if(mode==2)check(published==1&&!m.claims.contains(11)&&m.claims.contains(12),"only uncancelled level published");
  else check(published==2&&m.region->batches==(mode==3?2:1),"two levels published after durable commit");
 }
#endif
#ifdef OC_RESTORE_NEW
 for(int mode=0;mode<7;++mode){
  Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;OwnedColumnProducer producer(m,stream,backend);
  Chunk_Manager::Gpu_Generation_Request req{{12,3,-1},Dimension_Id::Terra,31,1,m.region};m.grant(req);
  m.region->written=mode!=6;GpuRecoveryWords words;words.blocks.fill(0x00020003u);words.metadata.fill(0x01020304u);words.blocks[25]=0x00010004u;
  std::optional<ClaimedGpuChunk> out;
  if(mode==6){check(!producer.start_restored(req,words),"no disk proof rejected");m.update();check(!m.claims.contains(31),"unproven claim released");continue;}
  check(producer.start_restored(req,words),"restore job accepted");
  check(producer.poll(out)==Poll::Pending && !stream.submissions,"restore waits for world owner");
  if(mode==4){producer.cancel();m.update();check(!m.claims.contains(31)&&!stream.submissions,"cancel pending restore");continue;}
  m.update();
  if(mode==5){m.region->written=false;check(producer.poll(out)==Poll::Rejected,"revoked proof rejected after grant");m.update();check(!m.claims.contains(31)&&!stream.submissions,"revoked grant released");continue;}
  if(mode==3){producer.cancel();m.update();check(!m.claims.contains(31)&&!stream.submissions,"cancel granted restore");continue;}
  stream.accept=mode!=1;stream.throws=mode==2;bool threw=false;Poll status=Poll::Pending;
  try{status=producer.poll(out);}catch(...){threw=true;}m.update();
  if(mode==0){check(status==Poll::Published&&out&&out->recoverySnapshotDurable()&&m.claims.at(31).bound,"durable direct admission");check(stream.captured.blockWords.size()==16384&&stream.captured.blockWords[25]==words.blocks[25]&&stream.captured.metaWords==std::vector<uint32_t>{0x01020304u},"exact dense and repeated word payload");check(!m.region->entered&&m.region->batches==0&&backend.lastSnapshot.expired(),"no generator or disk writer on restore");}
  if(mode==1)check(status==Poll::Rejected&&!out&&!m.claims.contains(31),"GPU refusal releases restore claim");
  if(mode==2)check(threw&&!out&&!m.claims.contains(31),"GPU exception releases restore claim");
 }
#endif
 // The production manager binds its generator once. Deliberately drop the
 // mock's reference here to verify the producer owns an independent lease.
 {Chunk_Manager m;VulkanChunkStreamGpu stream;VulkanMaterialWorldgen backend;
  std::weak_ptr<const World_Generator> weak=m.world;
  {OwnedColumnProducer producer(m,stream,backend);m.world.reset();
   check(!weak.expired(),"column producer retains attached generator lease");}
  check(weak.expired(),"column producer releases generator after destruction");
 }
 std::cout<<n<<'/'<<n<<'\n';
}
