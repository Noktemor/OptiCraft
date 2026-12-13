#include "world/chunks/Gpu_Claim_Publication_Inbox.h"
#include <cassert>
#include <algorithm>
#include <iostream>
#include <map>
#include <thread>
#include <vector>
#include <stdexcept>
#include <latch>
using Inbox=OptiCraft::Gpu_Claim_Publication_Inbox;
using Status=Inbox::Status;
int main(){
 int n=0;
 auto check=[&](bool ok,const char* name){if(!ok){std::cerr<<"FAIL "<<name<<'\n';std::exit(1);}++n;std::cout<<"PASS "<<name<<'\n';};
 Inbox q;
 std::map<uint64_t,bool> live;
 unsigned binds=0,rollbacks=0;
 bool refuse=false,throwBind=false,failRollback=false;
 auto bind=[&](Inbox::Request r){++binds;if(throwBind)throw std::runtime_error("bind");auto it=live.find(r.claim);if(refuse||it==live.end()||it->second)return false;it->second=true;return true;};
 auto rollback=[&](Inbox::Request r,bool bound){++rollbacks;if(failRollback)return false;auto it=live.find(r.claim);if(it!=live.end() && it->second==bound)live.erase(it);return true;};
 auto request=[&](uint64_t id,uint64_t gen=1){live[id]=false;return q.submit({-4,2,8,1,id,gen});};
 auto drain=[&](uint64_t gen=1,bool closing=false){return q.drain(gen,bind,rollback,closing);};
 check(!q.submit({0,0,0,0,0,1}),"zero claim rejected");
 auto t=request(1);check(t&&t.status()==Status::Pending&&!live[1],"submission does not mutate owner");
 check(!q.submit({1,1,1,1,1,1}),"duplicate pending ticket rejected");
 check(!t.begin_submission()&&!t.commit(),"cannot submit or commit pending ticket");
 check(drain()==1&&t.status()==Status::Granted&&live[1],"owner grant pins exclusion");
 check(t.begin_submission()&&t.status()==Status::Submitting,"begin GPU submission");
 drain();check(live[1]&&q.pending()==1,"in-flight submission not reclaimed");
 check(t.commit()&&t.status()==Status::Committed,"successful GPU admission commit");
 t.abandon();drain();check(live[1]&&q.pending()==0,"committed authority not rolled back");
 auto dup=q.submit({-4,2,8,1,1,1});drain();check(dup.status()==Status::Rejected&&live[1],"duplicate of committed claim does not release source");
 auto a=request(2);a.abandon();drain();check(!live.contains(2),"abandon pending cancels exact claim");
 {auto b=request(3);drain();check(live[3],"grant before producer destruction");}drain();check(!live.contains(3),"destructor abandons unused grant");
 auto c=request(4);drain();c.begin_submission();c.abandon();drain();check(!live.contains(4),"GPU rejection rolls back bound claim");
 auto d=request(5);drain();d.begin_submission();try{throw std::runtime_error("GPU");}catch(...){d.abandon();}drain();check(!live.contains(5),"GPU exception rolls back bound claim");
 refuse=true;auto e=request(6);drain();check(e.status()==Status::Rejected&&!live.contains(6),"owner policy rejection cancels pending claim");refuse=false;
 throwBind=true;auto f=request(7);drain();check(f.status()==Status::Rejected&&!live.contains(7),"transactional bind exception");throwBind=false;
 auto g=request(8);drain();g.abandon();failRollback=true;drain();check(q.pending()==1&&live[8],"failed rollback kept for retry");failRollback=false;drain();check(q.pending()==0&&!live.contains(8),"rollback retry succeeds");
 auto h=request(9);auto moved=std::move(h);check(!h&&moved,"ticket move transfers responsibility");auto i=request(10);moved=std::move(i);drain();check(!live.contains(9)&&live[10],"move assignment abandons previous ticket");moved.abandon();drain();
 std::vector<Inbox::Ticket> tickets;for(uint64_t k=20;k<28;++k)tickets.push_back(request(k));check(q.pending()==8&&!q.submit({0,0,0,0,28,1}),"bounded inbox rejects ninth request");
 check(drain()==2&&std::count_if(tickets.begin(),tickets.end(),[](const auto& t){return t.status()==Status::Granted;})==2,"two binds per update");for(int j=0;j<3;++j)drain();check(std::all_of(tickets.begin(),tickets.end(),[](const auto& t){return t.status()==Status::Granted;}),"bounded backlog eventually granted");tickets.clear();drain();check(q.pending()==0,"all abandoned grants reclaimed");
 auto old=request(40);live.erase(40);auto newTicket=request(41,2);drain(2);check(old.status()==Status::Rejected&&newTicket.status()==Status::Granted,"old generation rejected; new grant survives");newTicket.abandon();drain(2);
 auto closePending=request(42,2);auto closeGranted=request(43,2);drain(2);auto closeOther=request(44,2);check(drain(2,true)==0&&q.pending()==0&&!live.contains(42)&&!live.contains(43)&&!live.contains(44),"quiescent teardown does not grant work");check(closeOther.status()==Status::Abandoned&&closeGranted.status()==Status::Abandoned,"teardown invalidates unused tickets");
 // Continuous refill cannot starve existing entries in higher slots.
 {
  Inbox fair;std::array<Inbox::Ticket,8> waiting;for(size_t k=0;k<8;++k){live[60+k]=false;waiting[k]=fair.submit({0,0,0,0,60+k,2});}
  fair.drain(2,bind,rollback);waiting[0].abandon();waiting[1].abandon();
  fair.drain(2,bind,rollback); // release first pair; grant next pair
  live[70]=false;live[71]=false;auto refill0=fair.submit({0,0,0,0,70,2});auto refill1=fair.submit({0,0,0,0,71,2});
  fair.drain(2,bind,rollback);fair.drain(2,bind,rollback);
  check(waiting[7].status()==Status::Granted&&refill0.status()==Status::Pending,"round robin prevents starvation from reused low slots");
  for(auto& t:waiting)t.abandon();refill0.abandon();refill1.abandon();fair.drain(2,bind,rollback);
 }
 // Cancellation exactly while world owner is binding. No lock is held across callback.
 auto race=request(50,3);std::latch entered(1),proceed(1);std::thread owner([&]{q.drain(3,[&](auto r){entered.count_down();proceed.wait();return bind(r);},rollback);});entered.wait();race.abandon();auto unrelated=q.submit({0,0,0,0,51,3});proceed.count_down();owner.join();check(!live.contains(50),"abandon racing successful bind rolls back exact claim");check(unrelated.status()==Status::Pending,"foreign ingress proceeds during owner callback");unrelated.abandon();drain(3);
 // Six concurrent submitters, all unique, exactly bounded acceptance.
 std::array<std::vector<Inbox::Ticket>,6> sends;std::vector<std::thread> workers;for(int k=0;k<6;++k)workers.emplace_back([&,k]{for(int j=0;j<20;++j){auto t=q.submit({k,j,0,0,uint64_t(100+k*20+j),4});if(t)sends[k].push_back(std::move(t));}});for(auto& w:workers)w.join();size_t accepted=0;for(auto& s:sends)accepted+=s.size();check(accepted==8&&q.pending()==8,"concurrent ingress stays within capacity");for(auto& s:sends)s.clear();drain(4);check(q.pending()==0,"concurrent accepted tickets all reclaimed");
 // Repeated producer/owner overlap. The producer never touches owner map.
 for(uint64_t k=1000;k<2000;++k){live[k]=false;auto ticket=q.submit({1,2,3,0,k,5});std::thread gpu([&]{while(ticket.status()==Status::Pending)std::this_thread::yield();if(ticket.begin_submission()){if(k%2)ticket.commit();else ticket.abandon();}});drain(5);gpu.join();drain(5);if(k%2 ? !live.contains(k)||!live[k] : live.contains(k))return 2;live.erase(k);}
 check(q.pending()==0,"1000 concurrent grant/commit or abort transactions");
 std::cout<<n<<'/'<<n<<'\n';
}
