#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#include <atomic>
#include <iostream>
#include <thread>
using Q=OptiCraft::Gpu_Promotion_Commit_Inbox;
using S=Q::Status;
int n=0,pass=0;
void check(bool b,const char* text){++n;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<text<<'\n';}
Q::Payload payload(uint64_t t){return {t,t+100,1,2,3,4,{0x12345678u},{0x87654321u}};}
int main(){
 {Q q;auto a=q.submit(payload(1));auto b=q.submit(payload(2));check(a&&b&&!q.submit(payload(3))&&!q.submit(payload(1)),"capacity and duplicate ticket");
  check(a.status()==S::Pending&&b.status()==S::Pending,"no producer-side commit");
  check(q.drain([](auto& p){return p.ticket==1&&p.claim==101&&p.x==1&&p.y==2&&p.z==3&&p.dimension==4&&p.blocks[0]==0x12345678u&&p.meta[0]==0x87654321u;})==1&&a.status()==S::Committed&&b.status()==S::Pending,"payload intact; one owner apply per update");
  check(q.drain([](auto&){return false;})==1&&b.status()==S::Rejected&&bool(q.submit(payload(3))),"rejection and slot reuse");}
 {Q q;auto a=q.submit(payload(4));check(a.cancel()&&!a.cancel()&&q.drain([](auto&){return true;})==0&&a.status()==S::Canceled,"cancel before owner prevents publication");}
 {Q q;auto a=q.submit(payload(5));q.invalidate(4);check(a.status()==S::Pending,"stale invalidation cannot cancel newer ticket");q.invalidate(5);check(a.status()==S::Canceled&&q.drain([](auto&){return true;})==0,"owner invalidation rejects exact ticket");}
 {Q q;auto a=q.submit(payload(6));auto b=q.submit(payload(7));q.reset();check(a.status()==S::Canceled&&b.status()==S::Canceled&&bool(q.submit(payload(8))),"reset cancels all pending and frees capacity");}
 {Q q;auto a=q.submit(payload(9));auto b=q.submit(payload(10));q.drain([](auto&){return true;},true);check(a.status()==S::Canceled&&b.status()==S::Canceled,"detach never applies pending payload");}
 {Q q;bool ok=true;for(uint64_t i=11;i<1011;++i){auto a=q.submit(payload(i));std::atomic<bool> entered=false,finished=false;bool canceled=true;std::thread t([&]{while(!entered.load(std::memory_order_acquire))std::this_thread::yield();canceled=a.cancel();finished.store(true,std::memory_order_release);});q.drain([&](auto& p){entered.store(true,std::memory_order_release);while(!finished.load(std::memory_order_acquire))std::this_thread::yield();return p.ticket==i;});t.join();ok &= !canceled&&a.status()==S::Committed&&!a.cancel();}check(ok,"1000 cancellation-vs-applying races; committed authority cannot revert");}
 {Q q;bool ok=true;for(uint64_t i=1011;i<2011;++i){auto a=q.submit(payload(i));std::thread t([&]{a.cancel();});auto count=q.drain([](auto&){return true;});t.join();auto s=a.status();ok &= (count==1&&s==S::Committed)||(count==0&&s==S::Canceled);q.drain([](auto&){return false;});}check(ok,"1000 simultaneous cancel/apply races: exactly one terminal outcome");}
 {Q q;auto bad=payload(0);check(!q.submit(std::move(bad)),"zero ticket rejected");bad=payload(99);bad.meta.clear();check(!q.submit(std::move(bad)),"missing metadata rejected");}
 {Q q;auto a=q.submit(payload(10001));auto b=q.submit(payload(10002));
  check(q.drain([](auto&){return Q::Apply_Result::Accepted;})==1&&a.status()==S::Accepted&&!a.cancel(),"accepted nonterminal and noncancelable");
  check(!q.submit(payload(10001))&&!q.submit(payload(10003)),"accepted holds its slot and exact ticket");
  q.invalidate(10001);q.reset();check(a.status()==S::Accepted&&b.status()==S::Canceled,"settings reset preserves accepted");
  check(!q.publish_accepted(10002)&&q.publish_accepted(10001)&&!q.publish_accepted(10001)&&a.status()==S::Committed,"exact publication once");
  check(bool(q.submit(payload(10003))),"publication frees capacity");}
 {Q q;auto a=q.submit(payload(10004));q.drain([](auto&){return Q::Apply_Result::Accepted;});
  check(q.discard_accepted(10004)&&a.status()==S::Canceled&&!q.discard_accepted(10004),"explicit teardown discards accepted only once");}
 std::cout<<pass<<'/'<<n<<'\n';return pass==n?0:1;
}
