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
#ifdef OC_PROM_CANCEL_NEW
#include "world/chunks/Gpu_Promotion_Cancel_Inbox.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#if __has_include("world/chunks/Gpu_Persistence_Region_Inbox.h")
#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#endif
#endif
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
 uint64_t m_column_backlog_generation=8;bool m_load_backlog=false;
 static inline uint64_t next=0;static uint64_t allocate_promotion_ticket(){return ++next;}
 bool promotion_reserved(glm::ivec3 p)const{return std::any_of(m_promotions.begin(),m_promotions.end(),[&](auto r){return r.ticket&&r.position==p;});}
 bool promotion_eligible(glm::ivec3)const{return true;}
 bool gpu_chunk_claim_current(glm::ivec3 p,uint64_t c)const{auto i=m_gpu_chunk_claims.find(p);return i!=m_gpu_chunk_claims.end()&&i->second.serial==c;}
 uint64_t reserve_gpu_chunk_promotion(const glm::ivec3&,Dimension_Id,uint64_t);
 bool cancel_gpu_chunk_promotion(uint64_t);void cancel_all_gpu_promotions();
#ifdef OC_PROM_CANCEL_NEW
 OptiCraft::Gpu_Promotion_Cancel_Inbox m_gpu_promotion_cancel_inbox;
 OptiCraft::Gpu_Promotion_Commit_Inbox m_gpu_promotion_commit_inbox;
#if __has_include("world/chunks/Gpu_Persistence_Region_Inbox.h")
 OptiCraft::Gpu_Persistence_Region_Inbox<int> m_gpu_persistence_region_inbox;
#endif
 bool defer_gpu_chunk_promotion_cancel(uint64_t t){return m_gpu_promotion_cancel_inbox.request(t);}
 size_t drain_gpu_chunk_promotion_cancels();
#ifdef OC_PROM_REQUEST_NEW
 OptiCraft::Gpu_Promotion_Request_Inbox m_gpu_promotion_request_inbox;
 size_t drain_gpu_promotion_requests(bool closing=false);
 bool gpu_promotion_ticket_active(uint64_t t)const{return m_gpu_promotion_cancel_inbox.active(t);}
#endif
#endif
};
struct Key {int x,y,z,dimension;auto operator<=>(const Key&)const=default;};
struct VulkanChunkStreamGpu {
 enum class OwnershipState {Resident,Promoting};
 struct OwnershipToken{Key key;auto operator<=>(const OwnershipToken&)const=default;};
 struct PromotionToken{OwnershipToken source;uint64_t cpuTicket;};
 bool fail=false,refuseCancel=false;OwnershipState state=OwnershipState::Resident;
 auto ownershipState(OwnershipToken)const{return state;}
 std::optional<PromotionToken> beginOwnedPromotion(OwnershipToken owner,uint64_t t){if(fail)return {};state=OwnershipState::Promoting;return PromotionToken{owner,t};}
 bool cancelOwnedPromotion(PromotionToken){if(refuseCancel)return false;state=OwnershipState::Resident;return true;}
};
struct ClaimedGpuChunk{Chunk_Manager* managerPtr;Chunk_Manager* manager()const{return managerPtr;}VulkanChunkStreamGpu::OwnershipToken token;uint64_t id;auto owner()const{return token;}auto claim()const{return id;}};
glm::ivec3 claimedPosition(const ClaimedGpuChunk& c){return {c.token.key.x,c.token.key.y,c.token.key.z};}
bool claimedChunkCurrent(Chunk_Manager& m,const ClaimedGpuChunk& c){return c.manager()==&m&&m.gpu_chunk_claim_current(claimedPosition(c),c.claim());}
#include "promotion_cancel_extracted.inc"
// Legacy cancellation test explicitly drives the owner before the GPU call.
// The new request/scheduler tests exercise the asynchronous boundary itself.
#ifdef OC_PROM_REQUEST_NEW
auto beginForCancelTest(Chunk_Manager& m,VulkanChunkStreamGpu& stream,const ClaimedGpuChunk& c){
 auto h=m.m_gpu_promotion_request_inbox.submit({c.token.key.x,c.token.key.y,c.token.key.z,1,c.claim()});
 m.drain_gpu_promotion_requests();const auto t=h.take();m.drain_gpu_promotion_requests();return beginOwnedChunkPromotion(m,stream,c,t);
}
#else
auto beginForCancelTest(Chunk_Manager& m,VulkanChunkStreamGpu& stream,const ClaimedGpuChunk& c){return beginOwnedChunkPromotion(m,stream,c);}
#endif
int n=0,passed=0;void check(bool b,const char* s){++n;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<s<<'\n';}
int main(){
 Chunk_Manager m;VulkanChunkStreamGpu stream;glm::ivec3 p{1,0,0},q{2,0,0},r{3,0,0};
 m.m_gpu_chunk_claims[p]={101,true};m.m_gpu_chunk_claims[q]={102,true};m.m_gpu_chunk_claims[r]={103,true};
 ClaimedGpuChunk c{&m,{{1,0,0,1}},101};
 auto t=beginForCancelTest(m,stream,c);check(t.has_value()&&m.promotion_reserved(p),"reservation before readback");
 check(!m.reserve_gpu_chunk_promotion(p,1,101),"duplicate rejected");
 stream.refuseCancel=true;check(!cancelOwnedChunkPromotion(m,stream,c,*t)&&m.promotion_reserved(p),"failed GPU cancel leaves CPU reservation");stream.refuseCancel=false;
 check(cancelOwnedChunkPromotion(m,stream,c,*t),"GPU cancel accepted");
 check(m.promotion_reserved(p)&&!m.m_load_backlog,"graphics cancel must not mutate CPU reservation or backlog");
#ifdef OC_PROM_CANCEL_NEW
 check(m.drain_gpu_chunk_promotion_cancels()==1,"owner consumes cancellation");
#endif
 check(!m.promotion_reserved(p)&&m.m_load_backlog,"CPU exclusion removed, backlog rearmed");
 stream.fail=true;m.m_load_backlog=false;
 check(!beginForCancelTest(m,stream,c),"failed GPU readback setup");
 check(m.promotion_reserved(p)&&!m.m_load_backlog,"failed setup defers cancellation too");
#ifdef OC_PROM_CANCEL_NEW
 check(m.drain_gpu_chunk_promotion_cancels()==1,"owner drains failed setup");
#endif
 check(!m.promotion_reserved(p),"failed setup not leaked");
 auto a=m.reserve_gpu_chunk_promotion(p,1,101),b=m.reserve_gpu_chunk_promotion(q,1,102);
 check(a&&b&&!m.reserve_gpu_chunk_promotion(r,1,103),"two slots, bounded capacity");
#ifdef OC_PROM_CANCEL_NEW
 check(!m.defer_gpu_chunk_promotion_cancel(0)&&!m.defer_gpu_chunk_promotion_cancel(t->cpuTicket),"zero and stale rejected");
 check(m.defer_gpu_chunk_promotion_cancel(a)&&m.defer_gpu_chunk_promotion_cancel(a),"duplicate coalesces");
 check(m.drain_gpu_chunk_promotion_cancels()==1&&m.promotion_reserved(q),"only exact slot removed");
 auto a2=m.reserve_gpu_chunk_promotion(p,1,101);check(a2&&a2!=a&&!m.defer_gpu_chunk_promotion_cancel(a),"stale ticket cannot target reused slot");
 check(m.defer_gpu_chunk_promotion_cancel(a2)&&m.defer_gpu_chunk_promotion_cancel(b),"both slots queued");
 check(m.drain_gpu_chunk_promotion_cancels()==2&&!m.promotion_reserved(p)&&!m.promotion_reserved(q),"both drained");
 auto stale=m.reserve_gpu_chunk_promotion(p,1,101);m.defer_gpu_chunk_promotion_cancel(stale);m.cancel_all_gpu_promotions();
 auto fresh=m.reserve_gpu_chunk_promotion(p,1,101);check(fresh&&!m.defer_gpu_chunk_promotion_cancel(stale)&&m.drain_gpu_chunk_promotion_cancels()==0,"world reset removes pending ticket");m.cancel_all_gpu_promotions();
 // Exercise concurrent ingress while the real owner drains and reuses slots.
 std::atomic<uint64_t> published{0};std::atomic<bool> stop{false};std::atomic<unsigned> requests{0};
 std::vector<std::thread> threads;for(int i=0;i<6;++i)threads.emplace_back([&]{while(!stop.load()){if(m.defer_gpu_chunk_promotion_cancel(published.load()))++requests;std::this_thread::yield();}});
 bool ok=true;for(int i=0;i<1000;++i){auto ticket=m.reserve_gpu_chunk_promotion(p,1,101);if(!ticket){ok=false;break;}published=ticket;while(!m.m_gpu_promotion_cancel_inbox.canceled(ticket))std::this_thread::yield();ok &= m.drain_gpu_chunk_promotion_cancels()==1&&!m.promotion_reserved(p);}
 stop=true;for(auto& th:threads)th.join();check(ok&&requests>=1000,"1000 owner drains with six concurrent senders");
 check(m.drain_gpu_chunk_promotion_cancels()==0,"no leftover cancellation");
#else
 m.cancel_all_gpu_promotions();
#endif
 check(!m.promotion_reserved(p)&&!m.promotion_reserved(q),"teardown removes reservations");
 std::cout<<passed<<'/'<<n<<'\n';return passed==n?0:1;
}
