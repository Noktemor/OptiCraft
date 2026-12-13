#include "core/game/Gameplay_Input_Inbox.h"
#include <atomic>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>
using I=Gameplay_Input_Inbox;
int checks=0, passed=0;
void check(bool ok,const char* name){++checks;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
struct Inv {int slot=0;std::vector<int> calls;void select_previous(){slot=(slot+8)%9;calls.push_back(-1);}void select_next(){slot=(slot+1)%9;calls.push_back(-2);}void select_index(size_t i){slot=i;calls.push_back(int(i));}};
int main(){
 I q; I::Frame f; auto t=q.ticket();
 check(!q.take(),"empty queue");
 f.keys=I::Previous|I::Next|I::Jump; f.scroll=1; f.slot=4; f.forward=1; f.look.front={1,2,3};f.ctrl_held=true;
 check(q.post(t,f)==I::Result::Accepted,"publish value packet"); f.slot=8; f.look.front={0,0,0};
 auto p=q.take();check(p&&p->frame.slot==4&&p->frame.look.front[1]==2&&p->frame.ctrl_held&&p->frame.pressed(I::Jump),"packet independent of producer");
 Inv inv; p->frame.apply_hotbar(inv);check(inv.slot==4&&inv.calls==std::vector<int>{-1,-2,-1,4},"hotbar precedence previous next scroll digit");
 I::Frame scroll;scroll.scroll=-1;scroll.apply_hotbar(inv);check(inv.slot==5,"negative scroll next");scroll.scroll=.5;scroll.slot=9;scroll.apply_hotbar(inv);check(inv.slot==5,"threshold and invalid slot");
 for(size_t n=0;n<I::capacity;++n){f.slot=int(n);if(q.post(t,f)!=I::Result::Accepted)return 2;}
 check(q.post(t,f)==I::Result::Full,"bounded explicit overflow");
 bool order=true;for(size_t n=0;n<I::capacity;++n){auto v=q.take();order&=v&&v->frame.slot==int(n);}check(order&&!q.take(),"FIFO unchanged after overflow");
 if(q.post(t,f)!=I::Result::Accepted)return 2;auto held=q.take();if(q.post(t,f)!=I::Result::Accepted)return 2;q.reset();check(!q.take(),"world reset clears pending");check(!q.current(held->ticket)&&q.post(t,f)==I::Result::Stale,"old captured and in-flight ticket invalidated");
 auto fresh=q.ticket();check(q.post(fresh,f)==I::Result::Accepted&&q.take()->ticket.generation==fresh.generation,"new generation accepts input");
 constexpr int count=20000;std::atomic<bool> good{true};std::thread prod([&]{for(int n=0;n<count;++n){I::Frame x;x.slot=n;x.keys=(n%2)?I::Dismount:I::Jump;x.forward=float(n);x.look.right={float(n),1,2};while(q.post(fresh,x)==I::Result::Full)std::this_thread::yield();}});
 for(int n=0;n<count;){auto x=q.take();if(!x){std::this_thread::yield();continue;}if(x->frame.slot!=n||x->frame.forward!=n||x->frame.look.right[0]!=n||!x->frame.pressed((n%2)?I::Dismount:I::Jump))good=false;++n;}prod.join();check(good&&!q.take(),"20000 concurrent packets and wraparound");
 {
  using namespace std::chrono_literals;
  I controls; const auto epoch=controls.ticket();
  const I::Clock::time_point start{10s};
  I::Frame levels;levels.forward=1;levels.look.yaw=31.f;
  bool smooth=true;
  for(unsigned i=0;i<4096;++i)
      smooth&=controls.post(epoch,levels,start)==I::Result::Accepted;
  check(smooth&&!controls.take(),"4096 movement updates consume no discrete capacity");
  I::Frame hotbar;hotbar.slot=5;
  check(controls.post(epoch,hotbar,start)==I::Result::Accepted&&controls.take()->frame.slot==5,
      "hotbar survives frontend-only burst");
  for(size_t n=0;n<I::capacity;++n)(void)controls.post(epoch,hotbar,start);
  I::Frame stop;stop.look.yaw=87.f;
  check(controls.post(epoch,stop,start)==I::Result::Accepted&&
      controls.ride_levels(start).forward==0&&controls.ride_levels(start).look.yaw==87.f,
      "neutral and new look bypass full discrete FIFO");
  levels.keys=I::Jump;
  check(controls.post(epoch,levels,start)==I::Result::Full&&controls.ride_levels(start).forward==1,
      "discrete overflow reported without dropping fresh levels");
  check(controls.ride_levels(start+1s).forward==0,"stale held movement expires");
  controls.reset();const auto next=controls.ticket();
  check(!controls.take()&&controls.ride_levels(start).forward==0,"reset clears movement and discrete work");
  check(controls.post(epoch,levels,start)==I::Result::Stale&&controls.ride_levels(start).forward==0,
      "stale world cannot publish ride levels");
  I::Frame ctrl;ctrl.ctrl_held=true;ctrl.ctrl_pressed=true;
  (void)controls.post(next,ctrl,start);
  check(!controls.take()&&std::abs(controls.ride_levels(start+150ms).ctrl_held_seconds-.15f)<.001f,
      "Ctrl hold uses monotonic duration, not renderer delta");
  ctrl.ctrl_held=false;ctrl.ctrl_pressed=false;ctrl.ctrl_released=true;
  (void)controls.post(next,ctrl,start+180ms);
  const auto release=controls.take();
  check(release&&release->ctrl_released_after&&std::abs(*release->ctrl_released_after-.18f)<.001f&&
      !controls.ride_levels(start+180ms).ctrl_held&&!controls.take(),"release duration is retained exactly once");
  ctrl.ctrl_pressed=true;(void)controls.post(next,ctrl,start+300ms);
  const auto tap=controls.take();
  check(tap&&tap->ctrl_released_after==0.f&&!controls.take(),"press and release within one poll survives as a tap");
 }
 std::cout<<"RESULT "<<passed<<'/'<<checks<<'\n';return passed==checks?0:1;
}
