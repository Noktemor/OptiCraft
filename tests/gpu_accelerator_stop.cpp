#include "world/generation/OwnedWorldgenPreparationQueue.h"
#include "rendering/vulkan/streaming/GpuOwnedAdmissionBridge.h"
#include "world/chunks/Gpu_Claim_Publication_Inbox.h"
#include <future>
#include <iostream>
#include <set>
using namespace OptiCraft::Vulkan;
using namespace std::chrono_literals;
using Q=OwnedWorldgenPreparationQueue;
using Bridge=GpuOwnedAdmissionBridge<Q::Request,Q>;
int main(){
 int pass=0,total=0;
 auto check=[&](bool ok,const char* label){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 for(int round=0;round<10;++round){
  Chunk_Manager manager;manager.view->begin_generation(1);
  auto generator=std::make_shared<World_Generator>();generator->holdPreparation=true;
  auto q=std::make_shared<Q>(manager,generator,true);
  auto gate=Bridge::bind(q);gate->publish(8);auto cb=Bridge::callback(gate);
  bool accepted=true;for(int i=1;i<=8;++i){manager.view->grant(i,5,0,i,1);auto end=std::chrono::steady_clock::now()+1s;bool ok=false;do{gate->publish(8);ok=cb({{i,5,0},Dimension_Id::Overworld,uint64_t(i),1});if(!ok)std::this_thread::yield();}while(!ok&&std::chrono::steady_clock::now()<end);accepted &= ok;}
  check(accepted,"eight queued requests accepted");
  auto deadline=std::chrono::steady_clock::now()+2s;while(!generator->calls.load()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
  check(generator->calls.load()>0,"at least one preparation is blocked in generator");
  gate->close();
  auto stop=std::async(std::launch::async,[&]{
#ifdef BASELINE
   q->shutdown();
#else
   q->request_stop();
#endif
  });
  bool returned=stop.wait_for(100ms)==std::future_status::ready;
  check(returned,"stop returns without waiting for blocked generator");
  if(returned)stop.get();
  check(returned&&std::set<uint64_t>(manager.canceled.begin(),manager.canceled.end()).size()==8,"all eight claims canceled before generator exits");
  check(!cb({{9,5,0},Dimension_Id::Overworld,9,1}),"closed gate rejects work");
  generator->holdPreparation=false;if(!returned)stop.get();q->shutdown();
  check(manager.canceled.size()==8&&std::set<uint64_t>(manager.canceled.begin(),manager.canceled.end()).size()==8,"join leaves no duplicate or lost cancellations");
  auto stats=q->stats();check(stats.queued+stats.running+stats.ready+stats.failed+stats.draining==0,"all preparation slots reclaimed");
  check(!q->try_enqueue({{9,5,0},Dimension_Id::Overworld,9,1}),"stopped queue permanently rejects direct enqueue");
 }
 // Actual publication inbox: a granted but unsubmitted ticket must be rolled
 // back at detach; committed GPU ownership is not rolled back by this route.
 OptiCraft::Gpu_Claim_Publication_Inbox inbox;int bindings=0,rollbacks=0;bool bound=false;
 auto bind=[&](auto const&){++bindings;return true;};auto rollback=[&](auto const&,bool b){++rollbacks;bound=b;return true;};
 auto ticket=inbox.submit({1,5,0,0,1,1});inbox.drain(1,bind,rollback);check(ticket.status()==decltype(inbox)::Status::Granted,"publication granted");ticket.abandon();inbox.drain(1,bind,rollback,true);check(rollbacks==1&&bound&&inbox.pending()==0,"detach rolls back abandoned bound grant");
 auto committed=inbox.submit({2,5,0,0,2,1});inbox.drain(1,bind,rollback);check(committed.begin_submission()&&committed.commit(),"committed source acknowledged");inbox.drain(1,bind,rollback,true);check(rollbacks==1&&inbox.pending()==0,"committed source not rolled back by inbox");
 std::cout<<pass<<'/'<<total<<'\n';return pass==total?0:1;
}
