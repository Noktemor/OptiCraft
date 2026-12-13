#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <optional>
#include <map>
#include <compare>
#include <thread>
#include <vector>
#include <stdexcept>
#include <string>
#include "world/chunks/Gpu_Promotion_Cancel_Inbox.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#if __has_include("world/chunks/Gpu_Persistence_Region_Inbox.h")
#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#endif
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#ifdef OC_PROM_REQUEST_NEW
#include "world/chunks/Gpu_Promotion_Request_Inbox.h"
#endif
namespace glm {struct ivec3 {int x=0,y=0,z=0;auto operator<=>(const ivec3&) const=default;};}
using Dimension_Id=uint16_t;
struct Generator {Dimension_Id get_dimension_id()const{return 1;}};
struct Chunk_Manager {
 Generator generator;Generator* m_world_generator=&generator;
 struct Reservation{uint64_t ticket=0;glm::ivec3 position{};uint64_t claim=0;};
 std::array<Reservation,2> m_promotions{};
 struct Claim{uint64_t serial;bool bound;};std::map<glm::ivec3,Claim> m_gpu_chunk_claims;
 uint64_t m_column_backlog_generation=8;bool m_load_backlog=false,eligible=true;
 static inline uint64_t next=0;static uint64_t allocate_promotion_ticket(){return ++next;}
 bool promotion_reserved(glm::ivec3 p)const{return std::any_of(m_promotions.begin(),m_promotions.end(),[&](auto r){return r.ticket&&r.position==p;});}
 bool promotion_eligible(glm::ivec3)const{return eligible;}
 bool gpu_chunk_claim_current(glm::ivec3 p,uint64_t c)const{auto i=m_gpu_chunk_claims.find(p);return i!=m_gpu_chunk_claims.end()&&i->second.serial==c;}
 uint64_t reserve_gpu_chunk_promotion(const glm::ivec3&,Dimension_Id,uint64_t);
 bool cancel_gpu_chunk_promotion(uint64_t);void cancel_all_gpu_promotions();
 OptiCraft::Gpu_Promotion_Cancel_Inbox m_gpu_promotion_cancel_inbox;
 OptiCraft::Gpu_Promotion_Commit_Inbox m_gpu_promotion_commit_inbox;
#if __has_include("world/chunks/Gpu_Persistence_Region_Inbox.h")
 OptiCraft::Gpu_Persistence_Region_Inbox<int> m_gpu_persistence_region_inbox;
#endif
 bool defer_gpu_chunk_promotion_cancel(uint64_t t){return m_gpu_promotion_cancel_inbox.request(t);}
 size_t drain_gpu_chunk_promotion_cancels();
#ifdef OC_PROM_REQUEST_NEW
 OptiCraft::Gpu_Promotion_Request_Inbox m_gpu_promotion_request_inbox;
 auto request_gpu_chunk_promotion(glm::ivec3 p,Dimension_Id d,uint64_t c){return m_gpu_promotion_request_inbox.submit({p.x,p.y,p.z,d,c});}
 size_t drain_gpu_promotion_requests(bool closing=false);
 bool gpu_promotion_ticket_active(uint64_t t)const{return m_gpu_promotion_cancel_inbox.active(t);}
#endif
 void update(){drain_gpu_chunk_promotion_cancels();
#ifdef OC_PROM_REQUEST_NEW
 drain_gpu_promotion_requests();
#endif
 }
};
using VkCommandBuffer=int;
struct StreamBatch{uint64_t streamRecordSerial;};
struct ChunkKey {int dimension,x,y,z;auto operator<=>(const ChunkKey&)const=default;};
struct VulkanChunkStreamGpu {
 enum class OwnershipState {Resident,Promoting,Retiring};
 struct OwnershipToken{VulkanChunkStreamGpu* owner;ChunkKey key;auto operator<=>(const OwnershipToken&)const=default;};
 struct PromotionToken{OwnershipToken source;uint64_t cpuTicket;};
 struct ResidentReadback{};
 static constexpr size_t kFrameSlots=2;
 bool readbackReady=false;
 bool fail=false,throws=false,recordFail=false;size_t starts=0,records=0;OwnershipState state=OwnershipState::Resident;
 std::optional<OwnershipState> ownershipState(OwnershipToken)const{return state;}
 std::optional<PromotionToken> beginOwnedPromotion(OwnershipToken owner,uint64_t t){++starts;if(throws)throw std::runtime_error("gpu");if(fail)return {};state=OwnershipState::Promoting;return PromotionToken{owner,t};}
 void abandonPromotionReplacement(OwnershipToken){}
 bool finishOwnedPromotion(PromotionToken,uint64_t=0){state=OwnershipState::Retiring;return true;}
 bool cancelOwnedPromotion(PromotionToken){state=OwnershipState::Resident;return true;}
 bool currentStreamFrame(VkCommandBuffer,uint32_t,const StreamBatch&)const{return true;}
 bool recordOwnedReadback(VkCommandBuffer,uint32_t,PromotionToken){++records;return !recordFail;}
 std::optional<ResidentReadback> takeOwnedReadback(uint32_t,PromotionToken){if(!readbackReady)return {};readbackReady=false;return ResidentReadback{};}
 bool residentReadbackQuiescent(const ResidentReadback&)const{return true;}
};
namespace OptiCraft::Vulkan {
struct ClaimedGpuChunk{Chunk_Manager* managerPtr;Chunk_Manager* manager()const{return managerPtr;}VulkanChunkStreamGpu::OwnershipToken token;uint64_t id;auto owner()const{return token;}auto claim()const{return id;}};
glm::ivec3 claimedPosition(const ClaimedGpuChunk& c){return {c.token.key.x,c.token.key.y,c.token.key.z};}
bool claimedChunkCurrent(Chunk_Manager& m,const ClaimedGpuChunk& c){return c.manager()==&m&&m.gpu_chunk_claim_current(claimedPosition(c),c.claim());}
bool releaseRetiredGpuChunk(Chunk_Manager&,VulkanChunkStreamGpu&,const ClaimedGpuChunk&){return true;}
using PromotionCommitInbox=OptiCraft::Gpu_Promotion_Commit_Inbox;
PromotionCommitInbox::Handle submitOwnedChunkPromotion(Chunk_Manager& m,VulkanChunkStreamGpu&,const ClaimedGpuChunk& c,VulkanChunkStreamGpu::PromotionToken t,VulkanChunkStreamGpu::ResidentReadback&){auto p=claimedPosition(c);return m.m_gpu_promotion_commit_inbox.submit({t.cpuTicket,c.claim(),p.x,p.y,p.z,1,{11},{22}});}
}
// Extracted definitions contain both global manager and Vulkan helper functions.
using namespace OptiCraft::Vulkan;
#include "promotion_request_extracted.inc"
inline bool worldgenParityAuditEnabled(){return false;}
#define LOG_INFO(...) ((void)0)
#include "promotion_scheduler_extracted.inc"
struct Light {bool recordedCurrent(VulkanChunkStreamGpu&,const StreamBatch&,ChunkKey)const{return true;}};
int n=0,passed=0;void check(bool b,const char* s){++n;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<s<<'\n';}
struct Scenario {
 Chunk_Manager m;VulkanChunkStreamGpu stream;OwnedChunkPromotionScheduler scheduler{m,stream};
 glm::ivec3 p{1,0,0};std::array<ClaimedGpuChunk,1> candidates{{{&m,{&stream,{1,1,0,0}},101}}};
 Gpu_World_Streaming::Window window{0,0,0,8,4,4};uint64_t serial=0;Light light;
 Scenario(){m.m_gpu_chunk_claims[p]={101,true};}
 auto pump(bool admit=true){return scheduler.pump(0,0,{++serial},window,1,candidates,light,light,admit);}
 auto complete(){auto first=pump();m.update();if(first.recorded)return first;return pump();}
 auto submit(){complete();stream.readbackReady=true;return pump();}
 size_t apply(bool ok=true){return m.m_gpu_promotion_commit_inbox.drain([&](const auto& r){
    if(!ok||!m.gpu_promotion_ticket_active(r.ticket)||!m.gpu_chunk_claim_current({r.x,r.y,r.z},r.claim))return false;
    return m.cancel_gpu_chunk_promotion(r.ticket); // simulated successful owner publication
 });}
};
int main(){
 {Scenario s;auto r=s.pump();check(r.accepted,"frame accepted");check(!r.recorded&&!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"graphics must not reserve CPU or start readback before owner grant");s.m.update();check(s.m.promotion_reserved(s.p),"owner reservation exists");if(!r.recorded)r=s.pump();check(r.recorded&&s.stream.starts==1&&s.stream.records==1,"one readback after grant");s.scheduler.cancelIdle();s.m.update();check(!s.m.promotion_reserved(s.p),"idle cancellation frees reservation");}
 {Scenario s;s.m.eligible=false;auto r=s.complete();check(!r.recorded&&!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"saved/ineligible owner denial never starts GPU readback");}
 {Scenario s;s.stream.fail=true;auto r=s.complete();check(!r.recorded,"GPU denial not recorded");s.m.update();check(!s.m.promotion_reserved(s.p),"GPU denial frees reservation");}
 {Scenario s;s.stream.recordFail=true;auto r=s.complete();check(!r.recorded&&r.canceled==1,"record failure cancels exact ticket");s.m.update();check(!s.m.promotion_reserved(s.p),"record failure releases CPU reservation");}
#ifdef OC_PROM_REQUEST_NEW
 {Scenario s;s.pump();s.window.x=100;s.pump();s.m.update();check(!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"teleport before grant prevents readback");}
 {Scenario s;s.pump();s.m.update();s.window.x=100;s.pump();s.m.update();check(!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"teleport after grant rolls back unused reservation");}
 {Scenario s;s.pump();s.m.update();s.m.cancel_all_gpu_promotions();s.pump();check(!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"reset invalidates granted ticket");}
 {Scenario s;s.pump();s.m.update();s.scheduler.cancelIdle();s.m.drain_gpu_promotion_requests(true);check(!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"detach rolls back granted request");}
 {Scenario s;s.pump();s.m.m_gpu_chunk_claims[s.p]={102,true};s.m.update();s.pump();check(!s.m.promotion_reserved(s.p)&&s.stream.starts==0,"old claim cannot reserve replacement coordinate");}
 {Scenario s;s.pump();s.m.update();s.stream.throws=true;bool caught=false;try{s.pump();}catch(const std::runtime_error&){caught=true;}s.m.update();check(caught&&!s.m.promotion_reserved(s.p),"GPU exception after take releases reservation");}
 using Q=OptiCraft::Gpu_Promotion_Request_Inbox;using S=Q::Status;
 {Q q;auto a=q.submit({1,0,0,1,1});auto b=q.submit({2,0,0,1,2});check(a&&b&&!q.submit({3,0,0,1,3})&&!q.submit({1,0,0,1,1}),"bounded ingress and duplicate rejection");size_t calls=0;auto reserve=[&](auto r){++calls;return r.claim+100;};auto cancel=[](uint64_t){};q.drain(reserve,cancel);check(calls==1&&a.status()==S::Granted&&b.status()==S::Pending,"one grant per owner update");q.drain(reserve,cancel);check(calls==2&&b.take()==102&&b.take()==0&&a.take()==101,"round robin and one-time ticket take");q.drain(reserve,cancel);check(bool(q.submit({3,0,0,1,3})),"taken slots reusable");}
 {Q q;auto a=q.submit({1,0,0,1,1});uint64_t canceled=0;q.drain([&](auto){a.abandon();return 777;},[&](uint64_t t){canceled=t;});check(canceled==777,"abandon during owner reserve rolls back exact ticket");}
 {Q q;auto a=q.submit({1,0,0,1,1});q.drain([](auto){return 42;},[](auto){});q.invalidate(42);check(a.status()==S::Rejected&&!a.take(),"owner invalidates unused grant");q.drain([](auto){return 0;},[](auto){});}
 {Q q;auto a=q.submit({1,0,0,1,1});q.reset();check(a.status()==S::Rejected&&!a.take(),"reset rejects pending handle");}
 {Q q;auto a=q.submit({1,0,0,1,1});q.drain([](auto)->uint64_t{throw std::runtime_error("reserve");},[](auto){});check(a.status()==S::Rejected,"reserve exception rejects transaction");}
 {Q q;bool ok=true;for(uint64_t i=1;i<=1000;++i){auto h=q.submit({1,0,0,1,i});std::atomic<bool> entered=false,done=false;std::thread canceler([&]{while(!entered.load())std::this_thread::yield();h.abandon();done=true;});uint64_t canceled=0;q.drain([&](auto){entered=true;while(!done.load())std::this_thread::yield();return i;},[&](auto t){canceled=t;});canceler.join();ok &= canceled==i;}check(ok,"1000 concurrent abandon/reserve transactions");}
#endif
 {Scenario s;auto r=s.submit();check(!r.committed&&r.blocked&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Promoting&&s.m.promotion_reserved(s.p),"readback submits but does not publish/retire");r=s.pump();check(r.blocked&&!r.committed,"pending owner ack keeps source pinned");check(s.apply()==1,"owner applies submitted data");r=s.pump();check(r.committed&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Retiring,"positive ack retires source");}
 {Scenario s;s.submit();s.window.x=100;auto r=s.pump();check(r.canceled==1&&s.apply()==0&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Resident,"teleport before apply cancels without CPU publication");s.m.update();check(!s.m.promotion_reserved(s.p),"canceled commit releases reservation");}
 {Scenario s;s.submit();s.apply();s.window.x=100;auto r=s.pump();check(r.committed&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Retiring,"teleport after apply cannot undo committed authority");}
 {Scenario s;s.submit();s.apply(false);auto r=s.pump();check(!r.committed&&r.canceled==1&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Resident,"owner refusal restores GPU authority");s.m.update();check(!s.m.promotion_reserved(s.p),"owner refusal releases reservation");}
 {Scenario s;s.submit();s.scheduler.cancelIdle();check(s.apply()==0,"idle detach cancels unapplied payload");s.m.update();check(!s.m.promotion_reserved(s.p),"idle detach clears reservation");}
 {Scenario s;s.submit();s.m.cancel_all_gpu_promotions();check(s.apply()==0,"world reset invalidates payload");auto r=s.pump();check(r.canceled==1,"world reset drops graphics attempt");}
 {Scenario s;s.submit();s.m.m_gpu_chunk_claims[s.p]={102,true};auto r=s.pump();check(r.canceled==1&&s.apply()==0,"stale claim can cancel exact GPU token");}
#ifdef OC_PROM_ACCEPTED
 {Scenario s;s.submit();uint64_t ticket=0;
  auto& q=s.m.m_gpu_promotion_commit_inbox;
  check(q.drain([&](const auto& r){ticket=r.ticket;s.m.cancel_gpu_chunk_promotion(ticket);return PromotionCommitInbox::Apply_Result::Accepted;})==1,"owner accepts but defers residency");
  auto r=s.pump();check(r.blocked&&!r.committed&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Promoting,"accepted source stays GPU-resident");
  s.window.x=100;s.m.cancel_all_gpu_promotions();r=s.pump();check(r.blocked&&!r.committed&&r.canceled==0&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Promoting,"camera and settings cannot cancel accepted handoff");
  check(q.publish_accepted(ticket),"owner publishes visible chunk");r=s.pump();check(r.committed&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Retiring,"visible acknowledgement retires source");}
 {Scenario s;s.submit();uint64_t ticket=0;auto& q=s.m.m_gpu_promotion_commit_inbox;
  q.drain([&](const auto& r){ticket=r.ticket;s.m.cancel_gpu_chunk_promotion(ticket);return PromotionCommitInbox::Apply_Result::Accepted;});
  s.scheduler.cancelIdle();check(s.scheduler.activeCount()==0&&s.stream.state==VulkanChunkStreamGpu::OwnershipState::Retiring,"idle detach does not restore GPU authority");
  check(q.publish_accepted(ticket),"CPU can finish journal after idle detach");}
#endif
 std::cout<<passed<<'/'<<n<<'\n';return passed==n?0:1;
}
