#include "world/chunks/Gpu_Claim_Read_View.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
#include <unordered_set>
#include <memory>
#include <stdexcept>
using OptiCraft::Gpu_Claim_Read_View;
int n=0,pass=0;
void check(bool b,const char* s){++n;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<s<<'\n';}
struct Position{int x,y,z;};
// Exact production drain and helper bodies are extracted by runner; only GPU
// ownership and authoritative world mutation are mocked.
struct Chunk_Manager{
 std::shared_ptr<Gpu_Claim_Read_View> m_gpu_claim_read_view=std::make_shared<Gpu_Claim_Read_View>(17);
 uint64_t m_generation_id=17;bool blocked=false;unsigned direct=0,attempts=0;
 std::shared_ptr<const Gpu_Claim_Read_View> gpu_claim_read_view()const{return m_gpu_claim_read_view;}
 bool gpu_chunk_claim_current(Position p,uint64_t c)const{return m_gpu_claim_read_view->current(p.x,p.y,p.z,c,m_generation_id);}
 bool release_gpu_chunk_claim(Position p,uint64_t c){++attempts;if(blocked&&p.x==1)return false;++direct;return m_gpu_claim_read_view->revoke(p.x,p.y,p.z,c);}
#ifdef OC_RETIRE_NEW
 bool defer_retired_gpu_chunk_release(Position p,uint64_t c){return m_gpu_claim_read_view->request_retirement(p.x,p.y,p.z,c);}
 size_t drain_retired_gpu_chunk_releases(bool closing=false);
#endif
};
struct VulkanChunkStreamGpu{
 struct OwnershipToken{VulkanChunkStreamGpu* owner;int key;};bool resident=true;
 bool ownershipState(OwnershipToken)const{return resident;}
};
struct ClaimedGpuChunk{Chunk_Manager* m; VulkanChunkStreamGpu::OwnershipToken t;uint64_t c;
 auto manager()const{return m;}auto owner()const{return t;}auto claim()const{return c;}};
Position claimedPosition(const ClaimedGpuChunk& c){return {c.t.key,0,0};}
#include "retirement_extracted.inc"
int main(){
 Chunk_Manager m,foreign;VulkanChunkStreamGpu stream,other;ClaimedGpuChunk c{&m,{&stream,1},123};
 auto& v=*m.m_gpu_claim_read_view;
 check(v.grant(1,0,0,123,17),"grant");
 check(claimedChunkCurrent(m,c),"exact current token");
 check(!releaseRetiredGpuChunk(m,stream,c)&&m.direct==0,"resident cannot release");
 stream.resident=false;
 check(!releaseRetiredGpuChunk(m,other,c)&&m.direct==0,"wrong stream rejected");
 check(!releaseRetiredGpuChunk(foreign,stream,c)&&foreign.direct==0,"wrong manager rejected");
 bool immediate=releaseRetiredGpuChunk(m,stream,c);
 check(!immediate&&m.direct==0&&v.current(1,0,0,123,17),"retirement waits for owner acknowledgement");
#ifdef OC_RETIRE_NEW
 check(v.pending_retirements()==1,"queued exact claim");
 check(!releaseRetiredGpuChunk(m,stream,c)&&v.pending_retirements()==1,"duplicate coalesces");
 m.blocked=true;
 check(m.drain_retired_gpu_chunk_releases()==0&&m.attempts==1&&v.pending_retirements()==1,"blocked promotion retried once, stays pinned");
 check(v.grant(2,0,0,124,17)&&v.request_retirement(2,0,0,124),"queue second claim");
 check(m.drain_retired_gpu_chunk_releases()==1&&v.current(1,0,0,123,17)&&!v.current(2,0,0,124,17),"blocked head does not starve second claim");
 m.blocked=false;
 check(m.drain_retired_gpu_chunk_releases()==1&&v.pending_retirements()==0,"owner confirms first retirement");
 check(releaseRetiredGpuChunk(m,stream,c)&&m.direct==2,"poll sees ack without duplicate release");
 check(v.grant(1,0,0,125,17),"replacement at same position");
 check(releaseRetiredGpuChunk(m,stream,c)&&v.current(1,0,0,125,17),"stale retirement cannot release replacement");
 check(!v.request_retirement(1,0,0,123),"stale enqueue rejected");
 v.begin_generation(18);m.m_generation_id=18;
 check(v.grant(1,0,0,200,18),"next generation grant");
 check(!v.request_retirement(1,0,0,125)&&v.pending_retirements()==0,"old generation cannot enqueue");
 // Insert and queue across rehash, then erase arbitrary queued nodes.
 constexpr int count=4096;
 bool ok=true;for(int i=0;i<count;++i)ok &= v.grant(i+10,0,0,1000+i,18)&&v.request_retirement(i+10,0,0,1000+i);
 check(ok&&v.pending_retirements()==count,"queued nodes survive rehash");
 for(int i=0;i<count;i+=2)ok &= v.revoke(i+10,0,0,1000+i);
 check(ok&&v.pending_retirements()==count/2,"arbitrary queued revocation unlinks nodes");
 check(m.drain_retired_gpu_chunk_releases()==128&&v.pending_retirements()==count/2-128,"normal budget 128");
 check(m.drain_retired_gpu_chunk_releases(true)==count/2-128&&v.pending_retirements()==0&&v.size()==1,"barrier drains remaining distinct claims");
 check(v.request_retirement(1,0,0,200),"queue prior to generation reset");
 v.begin_generation(19);m.m_generation_id=19;
 check(v.pending_retirements()==0&&v.size()==0,"generation reset clears intrusive links");
 // Six producers submit duplicate retirements while one owner drains.
 constexpr int many=7200;std::atomic<int> done{0},bad{0};
 for(int i=0;i<many;++i)if(!v.grant(i,0,0,50000+i,19))++bad;
 std::vector<std::thread> threads;
 for(int t=0;t<6;++t)threads.emplace_back([&,t]{for(int i=t;i<many;i+=6){if(!v.request_retirement(i,0,0,50000+i))++bad;(void)v.request_retirement(i,0,0,50000+i);}++done;});
 size_t released=0;while(done.load()!=6){released+=m.drain_retired_gpu_chunk_releases();std::this_thread::yield();}
 for(auto& t:threads)t.join();released+=m.drain_retired_gpu_chunk_releases(true);
 check(!bad&&released==many&&v.size()==0&&v.pending_retirements()==0,"7200 concurrent retirements no loss");
#else
 check(!v.current(1,0,0,123,17)&&m.direct==1,"baseline releases synchronously (observed)");
#endif
 std::cout<<pass<<'/'<<n<<'\n';return pass==n?0:1;
}
