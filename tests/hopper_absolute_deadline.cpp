#include "world/logic/Hopper_Schedule.h"
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace Hopper_Schedule;
using U64=std::uint64_t;
int main(){
 int total=0,passed=0;
 auto ck=[&](bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 const Key s{0,0,0},r{1,0,0},third{2,0,0},missing{3,0,0};
 for(bool receiver_first:{false,true})for(U64 previous:{0u,102u,108u}){
  Resident_Order order;if(receiver_first)order.insert(r);order.insert(s);if(!receiver_first)order.insert(r);
  std::map<Key,U64> deadlines{{r,previous}};int visits=0;bool ok=true;U64 first_ready=0;
  for(U64 t=100;t<=108;++t)order.tick(t,[&](const Key& k){
   if(k==s&&t==100){
    ok&=order.ticked_this_tick(r,t)==receiver_first&&order.receives_tick(r,t);
    Deadline_Admission recv(deadlines,r),send(deadlines,s);
    recv.commit(t+empty_receiver_delay(order,r,t));send.commit(t+Hopper_Cooldown::transfer_ticks);
    ok&=deadlines.at(r)==107&&deadlines.at(s)==108;
   }
   if(k==r){++visits;if(t>100&&!first_ready&&deadlines.at(r)<=t)first_ready=t;}
  });
  ck(ok&&visits==9&&first_ready==107,"both visit orders replace regular empty cooldown with absolute seven; sender eight");
 }
 {
  Resident_Order order;order.insert(s);order.insert(third);
  bool ok=true;int receiver_visits=0;
  order.tick(100,[&](const Key& k){if(k==s){
   ok&=empty_receiver_delay(order,missing,100)==8;
   order.insert(r);ok&=empty_receiver_delay(order,r,100)==8;
   ok&=empty_receiver_delay(order,third,100)==7;
  }else if(k==r)++receiver_visits;});
  ok&=receiver_visits==0;
  order.tick(101,[&](const Key& k){if(k==s)ok&=empty_receiver_delay(order,r,101)==7;if(k==r)++receiver_visits;});
  ck(ok&&receiver_visits==1,"mid-pass admission and absent receiver take eight, next real pass takes seven");
 }
 {
  // A removed and re-admitted node is a fresh block-entity registration.
  // Remove only an already-visited element: erasing the next iterator is
  // outside the scheduler's existing contract.
  Resident_Order order;order.insert(r);order.insert(s);
  bool ok=true;int visits=0;
  order.tick(100,[&](const Key& k){
   if(k==r)++visits;
   if(k==s){ok&=order.ticked_this_tick(r,100);
    order.erase(r);order.insert(r);
    ok&=!order.ticked_this_tick(r,100)&&empty_receiver_delay(order,r,100)==8;
   }
  });
  ok&=visits==1;
  order.tick(101,[&](const Key& k){
   if(k==r)++visits;
   if(k==s)ok&=empty_receiver_delay(order,r,101)==7;
  });
  ck(ok&&visits==2,"remove and re-register defers fresh receiver to next pass");
 }
 {
  Resident_Order order;order.insert(s);order.insert(r);bool saw=false;
  try{order.tick(100,[&](const Key&){throw std::runtime_error("injected");});}catch(const std::runtime_error&){saw=true;}
  ck(saw&&empty_receiver_delay(order,r,100)==8,"aborted pass restores eligibility scope");
 }
 {
  Resident_Order order;order.insert(s);order.insert(r);
  bool ok=true;std::map<Key,U64> deadlines;
  order.tick(100,[&](const Key& k){if(k==s){
   Deadline_Admission rejection(deadlines,r); // no commit
   ok&=deadlines.contains(r);
  }});
  ok&=deadlines.empty();
  order.tick(101,[&](const Key& k){if(k==s){
   reset_empty_receiver_deadline(order,r,101,deadlines[r]);
   ok&=deadlines[r]==108&&Hopper_Cooldown::remaining(deadlines[r],101)==7;
  }});
  ok&=Hopper_Cooldown::deadline(0,Hopper_Cooldown::remaining(deadlines[r],101))==7;
  ck(ok,"failed transfer leaves no deadline; saved remainder is seven without codec change");
 }
 {
  Resident_Order order;order.insert(s);order.insert(r);
  std::map<Key,U64> deadlines;order.tick(100,[&](const Key& k){if(k==s)reset_empty_receiver_deadline(order,r,100,deadlines[r]);});
  order.erase(r);auto shifted=Hopper_Cooldown::resume_after_unload(deadlines[r],100,120);
  order.tick(120,[&](const Key&){});
  order.insert(r);bool ok=shifted==127&&Hopper_Cooldown::remaining(shifted,120)==7;
  order.tick(121,[&](const Key& k){if(k==s)ok&=order.receives_tick(r,121);});
  ck(ok,"sleeping receiver preserves remainder and resumes against absolute clock");
 }
 std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";return passed!=total;
}
