// Isolated harness: the production recovery function is extracted by the runner.
// Real claim mirror and commit inbox; surrounding world scheduling is a stub.
#include "world/chunks/Gpu_Claim_Read_View.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#include "rendering/vulkan/core/VulkanDeviceLost.h"
#include <iostream>
#include <map>
#include <memory>
#include <cassert>
using Inbox=OptiCraft::Gpu_Promotion_Commit_Inbox;
struct Chunk_Manager {
    uint64_t m_generation_id=42,m_column_backlog_generation=42;
    bool m_load_backlog=false,stop=false,disabled=false,producer=true;
    std::map<int,uint64_t> m_gpu_chunk_claims;
    std::shared_ptr<OptiCraft::Gpu_Claim_Read_View> m_gpu_claim_read_view=std::make_shared<OptiCraft::Gpu_Claim_Read_View>(m_generation_id);
    Inbox inbox;
    unsigned reservations=1, publications=2,cancels=2;
    unsigned cpu_chunks=19; uint64_t cpu_arrival_ticket=7;
    void drain_gpu_generation_stop(bool closing=false){if(closing||stop){disabled=true;producer=false;stop=false;}}
    void cancel_all_gpu_promotions(){inbox.reset();reservations=0;}
    void drain_gpu_claim_publications(bool closing){assert(closing);publications=0;}
    void drain_deferred_gpu_claim_cancels(bool closing){assert(closing);cancels=0;}
    size_t recover_detached_gpu_claims();
};
#include "gpu_device_loss_recovery_body.inc"
int n=0,pass=0;
void check(bool good,const char* desc){++n;pass+=good;std::cout<<(good?"PASS ":"FAIL ")<<desc<<'\n';}
int main(){
    using namespace OptiCraft::Vulkan;
    bool lost=false;try{throwIfDeviceLost(VK_ERROR_DEVICE_LOST);}catch(const VulkanDeviceLost&){lost=true;}
    check(lost,"VK_ERROR_DEVICE_LOST typed classification");
    bool other=true;try{for(auto r:{VK_SUCCESS,VK_NOT_READY,VK_TIMEOUT,VK_ERROR_OUT_OF_HOST_MEMORY,VK_ERROR_OUT_OF_DATE_KHR})throwIfDeviceLost(r);}catch(...){other=false;}
    check(other,"unrelated VkResult does not report device loss");
    Chunk_Manager m;auto view=m.m_gpu_claim_read_view;
    bool seeded=true;for(int i=0;i<32768;++i){m.m_gpu_chunk_claims.emplace(i,uint64_t(i+100));seeded &= view->grant(i,0,0,i+100,42);if(i%2==0)seeded &= view->request_retirement(i,0,0,i+100);}
    check(seeded&&view->size()==32768&&view->pending_retirements()==16384,"maximum claims and queued retirements established");
    auto accepted=m.inbox.submit({7,100,0,0,0,0,{1},{2}});m.inbox.drain([](const auto&){return Inbox::Apply_Result::Accepted;});
    auto pending=m.inbox.submit({8,101,1,0,0,0,{3},{4}});
    check(m.recover_detached_gpu_claims()==32768,"all residual claims counted, including unacknowledged sources");
    check(m.m_gpu_chunk_claims.empty()&&view->size()==0&&view->pending_retirements()==0,"authoritative and mirrored claim tables plus retirement queue clear");
    check(m.disabled&&!m.producer&&!m.stop,"GPU admission disabled");
    check(!m.reservations&&!m.publications&&!m.cancels,"old ingress and reservations closed");
    check(m.m_generation_id==42&&m.cpu_chunks==19&&m.cpu_arrival_ticket==7,"CPU state and world generation unchanged");
    check(accepted.status()==Inbox::Status::Accepted&&pending.status()==Inbox::Status::Canceled,"accepted CPU authority survives, pending promotion canceled");
    check(m.inbox.publish_accepted(7)&&accepted.status()==Inbox::Status::Committed,"accepted CPU registration can finish");
    check(m.m_column_backlog_generation==0&&m.m_load_backlog,"CPU scheduler replan requested without movement");
    bool stale=true;for(int i=0;i<32768;++i)stale &= !view->current(i,0,0,i+100,42)&&!view->request_retirement(i,0,0,i+100);
    check(stale,"32768 old serials no longer authorize work or retirement");
    check(m.recover_detached_gpu_claims()==0&&m.m_gpu_chunk_claims.empty(),"recovery is idempotent");
    check(view->grant(0,0,0,100000,42)&&!view->revoke(0,0,0,100)&&view->current(0,0,0,100000,42),"old serial cannot revoke replacement at same world coordinate");
    std::cout<<pass<<'/'<<n<<'\n';return pass==n?0:1;
}
