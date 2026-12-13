#include "physics/Tnt_Queue.h"
#include <iostream>
#include <stdexcept>
#include <sstream>
int main(){int passed=0,total=0;auto test=[&](bool ok,const char* msg){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 auto ready=[](auto){return Tnt_Queue::State::Ready;};glm::ivec3 p{1,2,3};
 {Tnt_Queue q;q.arm(p,0,1);int attempts=0;auto fire=[&](auto){++attempts;return false;};auto n=q.step(1,ready,fire);test(n==0&&q.size()==1&&attempts==1,"rejected detonation remains pending");q.step(2,ready,fire);test(attempts==2&&q.size()==1,"retry retains fuse");}
 {Tnt_Queue q;q.arm(p,0,1);try{q.step(1,ready,[](auto)->bool{throw std::runtime_error("failure");});}catch(const std::runtime_error&){}test(q.size()==1,"throwing fire retains charge");int calls=0;q.step(2,ready,[&](auto){++calls;return true;});test(calls==1&&q.size()==0,"successful retry consumes charge");}
 {Tnt_Queue q;q.arm(p,0,3);int n=0;auto fire=[&](auto){++n;return true;};q.step(2,ready,fire);test(n==0&&q.size()==1,"normal fuse stays pending");q.step(3,ready,fire);test(n==1&&q.size()==0,"normal fuse fires once");}
 {Tnt_Queue q;
  test(!q.place_and_arm(p,100,Tnt_Queue::dispensed_delay,[]{return false;})&&!q.contains(p),"rejected outlet edit releases fuse");
  bool threw=false;
  try{q.place_and_arm(p,100,Tnt_Queue::dispensed_delay,[]()->bool{throw std::bad_alloc();});}catch(const std::bad_alloc&){threw=true;}
  test(threw&&!q.contains(p),"placement allocation failure leaves no queued charge");
  int writes=0;auto publish=[&]{++writes;return true;};
  test(q.place_and_arm(p,100,Tnt_Queue::dispensed_delay,publish)&&q.contains(p)&&writes==1,"accepted outlet publishes one armed charge");
  test(!q.place_and_arm(p,105,Tnt_Queue::dispensed_delay,publish)&&writes==1,"repeat does not replace or extend fuse");
  int fired=0;auto fire=[&](auto){++fired;return true;};
  q.step(179,ready,fire);test(fired==0&&q.contains(p),"fuse still pending at 79 ticks");
  q.step(180,ready,fire);test(fired==1&&!q.contains(p),"fuse triggers exactly at 80 ticks");
 }
 {Tnt_Queue before,after;
  test(!before.needs_snapshot(),"inactive world does not need fuse file");
  before.arm(p,10,80);
  std::stringstream snapshot;before.save(snapshot,42);
  test(snapshot.str()=="OC_TNT_FUSES 1 1\n1 2 3 48\n","save stores ticks left rather than old tick number");
  test(after.load(snapshot,200)&&after.needs_snapshot(),"reload resets base time");
  int fired=0;auto fire=[&](auto){++fired;return true;};
  after.step(247,ready,fire);test(fired==0,"reopened charge keeps remaining deadline");
  auto missing=[](auto){return Tnt_Queue::State::Missing;};
  after.step(248,missing,fire);test(fired==0&&after.contains(p),"expired charge waits for a resident chunk");
  after.step(249,ready,fire);test(fired==1&&!after.contains(p)&&after.needs_snapshot(),"loaded detonation updates the empty snapshot");
  std::stringstream cleared;after.save(cleared,249);
  test(cleared.str()=="OC_TNT_FUSES 1 0\n","after detonation the next save clears old timer");
  after.snapshot_written();test(!after.needs_snapshot(),"empty unchanged state no longer writes");
  for(const auto* bad:{"OC_TNT_FUSES 1 2\n1 2 3 4\n1 2 3 5\n",
                      "OC_TNT_FUSES 1 1\n1 2 3 0\n",
                      "OC_TNT_FUSES 1 1\n1 2 3 99999\n",
                      "OC_TNT_FUSES 1 1\n1 2 3",
                      "OC_TNT_FUSES 1 0\nunknown\n"}){
   std::stringstream data(bad);
   test(!before.load(data,0)&&before.size()==1&&before.contains(p),"invalid fuse file leaves previous state intact");
  }
 }
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
